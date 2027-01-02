// Copyright (c) 2009-2010 Satoshi Nakamoto
// Copyright (c) 2009-2018 The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <pow.h>

#include <arith_uint256.h>
#include <chain.h>
#include <primitives/block.h>
#include <uint256.h>
#include <crypto/common.h>
#include <sync.h>

#include <array>
#include <map>

unsigned int GetNextWorkRequiredLegacy(const CBlockIndex* pindexLast, const CBlockHeader *pblock, const Consensus::Params& params)
{
    assert(pindexLast != nullptr);
    unsigned int nProofOfWorkLimit = UintToArith256(params.powLimit).GetCompact();

    // Only change once per difficulty adjustment interval
    if ((pindexLast->nHeight+1) % params.DifficultyAdjustmentInterval() != 0)
    {
        if (params.fPowAllowMinDifficultyBlocks)
        {
            // Special difficulty rule for testnet:
            // If the new block's timestamp is more than 2* 10 minutes
            // then allow mining of a min-difficulty block.
            if (pblock->GetBlockTime() > pindexLast->GetBlockTime() + params.nPowTargetSpacing*2)
                return nProofOfWorkLimit;
            else
            {
                // Return the last non-special-min-difficulty-rules-block
                const CBlockIndex* pindex = pindexLast;
                while (pindex->pprev && pindex->nHeight % params.DifficultyAdjustmentInterval() != 0 && pindex->nBits == nProofOfWorkLimit)
                    pindex = pindex->pprev;
                return pindex->nBits;
            }
        }
        return pindexLast->nBits;
    }

    // Go back by what we want to be 14 days worth of blocks
    // This fixes an issue where a 51% attack can change difficulty at will.
    // Go back the full period unless it's the first retarget after genesis. Code courtesy of Art Forz
    int blockstogoback = params.DifficultyAdjustmentInterval()-1;
    if ((pindexLast->nHeight+1) != params.DifficultyAdjustmentInterval())
        blockstogoback = params.DifficultyAdjustmentInterval();

    // Go back by what we want to be 14 days worth of blocks
    const CBlockIndex* pindexFirst = pindexLast;
    for (int i = 0; pindexFirst && i < blockstogoback; i++)
        pindexFirst = pindexFirst->pprev;

    assert(pindexFirst);

    return CalculateNextWorkRequired(pindexLast, pindexFirst->GetBlockTime(), params);
}

unsigned int CalculateNextWorkRequired(const CBlockIndex* pindexLast, int64_t nFirstBlockTime, const Consensus::Params& params)
{
    if (params.fPowNoRetargeting)
        return pindexLast->nBits;

    // Limit adjustment step
    int64_t nActualTimespan = pindexLast->GetBlockTime() - nFirstBlockTime;
    if (nActualTimespan < params.nPowTargetTimespan/4)
        nActualTimespan = params.nPowTargetTimespan/4;
    if (nActualTimespan > params.nPowTargetTimespan*4)
        nActualTimespan = params.nPowTargetTimespan*4;

    // Retarget
    arith_uint256 bnNew;
    arith_uint256 bnOld;
    bnNew.SetCompact(pindexLast->nBits);
    bnOld = bnNew;
    const arith_uint256 bnPowLimit = UintToArith256(params.powLimit);
    bool fShift = bnNew.bits() > bnPowLimit.bits() - 1;
    if (fShift)
        bnNew >>= 1;
    bnNew *= nActualTimespan;
    bnNew /= params.nPowTargetTimespan;
    if (fShift)
        bnNew <<= 1;

    if (bnNew > bnPowLimit)
        bnNew = bnPowLimit;

    return bnNew.GetCompact();
}

namespace {
// ---------------------------------------------------------------------------
// Fast, bit-for-bit exact version of the per-algo "make it easier" loop in
// GetNextWorkRequiredMultiAlgo:
//
//     for (i = 0; i < n; i++) { bnNew *= (100 + adj); bnNew /= 100; }
//
// For an algo that has not been mined for a long time n is the size of that
// gap (hundreds of thousands of blocks), and GetBlockProof() evaluates this
// for every algo on every header, which is what made header sync crawl.
//
// Exactness: arith_uint256::operator*=(uint32_t) multiplies the 8 32-bit
// limbs and drops the final carry (i.e. it is modulo 2^256), and
// operator/=(arith_uint256(100)) is plain floor division. MulMod256DivSmall()
// performs exactly those two integer operations on the same limbs (the
// division as schoolbook long division by a small divisor, which has the same
// unique integer result), so each step is identical to the original. On top
// of that, results are memoized per starting value: f^n(x0) is continued from
// a remembered f^k(x0), k <= n, which is just function composition.
// Consensus results are unchanged; only the time to compute them is.
// ---------------------------------------------------------------------------
using Limbs = std::array<uint32_t, 8>;

Limbs ToLimbs(const arith_uint256& a)
{
    const uint256 u = ArithToUint256(a);
    Limbs l;
    for (int i = 0; i < 8; i++) l[i] = ReadLE32(u.begin() + 4 * i);
    return l;
}

arith_uint256 FromLimbs(const Limbs& l)
{
    uint256 u;
    for (int i = 0; i < 8; i++) WriteLE32(u.begin() + 4 * i, l[i]);
    return UintToArith256(u);
}

inline void MulMod256DivSmall(Limbs& x, uint32_t mul, uint32_t div)
{
    uint64_t carry = 0;
    for (int i = 0; i < 8; i++) {
        const uint64_t n = carry + (uint64_t)mul * x[i];
        x[i] = (uint32_t)n;
        carry = n >> 32; // final carry dropped: modulo 2^256, like operator*=(uint32_t)
    }
    uint64_t rem = 0;
    for (int i = 7; i >= 0; i--) {
        const uint64_t cur = (rem << 32) | x[i];
        x[i] = (uint32_t)(cur / div);
        rem = cur % div;
    }
}

struct EasierMemo {
    int steps;
    Limbs value;
};
Mutex g_easier_memo_mutex;
std::map<std::pair<uint256, uint32_t>, EasierMemo> g_easier_memo GUARDED_BY(g_easier_memo_mutex);
constexpr size_t EASIER_MEMO_MAX_ENTRIES = 50000;

arith_uint256 ApplyEasierSteps(const arith_uint256& start, uint32_t mul, int steps)
{
    const auto key = std::make_pair(ArithToUint256(start), mul);
    LOCK(g_easier_memo_mutex);
    Limbs v;
    int done = 0;
    auto it = g_easier_memo.find(key);
    if (it != g_easier_memo.end() && it->second.steps <= steps) {
        v = it->second.value;
        done = it->second.steps;
    } else {
        v = ToLimbs(start);
    }
    for (; done < steps; done++) MulMod256DivSmall(v, mul, 100);
    if (g_easier_memo.size() >= EASIER_MEMO_MAX_ENTRIES) g_easier_memo.clear();
    g_easier_memo[key] = EasierMemo{steps, v};
    return FromLimbs(v);
}
} // namespace

arith_uint256 MultiAlgoEasierStepsNaive(arith_uint256 bn, int local_adjustment, int steps)
{
    for (int i = 0; i < steps; i++) {
        bn *= (100 + local_adjustment);
        bn /= 100;
    }
    return bn;
}

arith_uint256 MultiAlgoEasierStepsFast(const arith_uint256& bn, int local_adjustment, int steps)
{
    return ApplyEasierSteps(bn, (uint32_t)(100 + local_adjustment), steps);
}

unsigned int GetNextWorkRequiredMultiAlgo(const CBlockIndex* pindexLast, const CBlockHeader *pblock, const Consensus::Params& params, int algoNum)
{
    // find first block in averaging interval
    // Go back by what we want to be nAveragingInterval blocks per algo
    const CBlockIndex* pindexFirst = pindexLast;
    for (int i = 0; pindexFirst && i < NUM_ALGOS * params.nAveragingInterval; i++) {
        pindexFirst = pindexFirst->pprev;
    }

    const CBlockIndex* pindexPrevAlgo = GetLastBlockIndexForAlgo(pindexLast, algoNum, params);
    if (!pindexPrevAlgo || !pindexFirst) {
        return InitialDifficulty(algoNum, params);
    }

    // Limit adjustment step
    // Use medians to prevent time-warp attacks
    int64_t nActualTimespan = pindexLast->GetMedianTimePast() - pindexFirst->GetMedianTimePast();
    nActualTimespan = params.nAveragingTargetTimespan + (nActualTimespan - params.nAveragingTargetTimespan) / 4;

    if (nActualTimespan < params.nMinActualTimespan)
        nActualTimespan = params.nMinActualTimespan;
    if (nActualTimespan > params.nMaxActualTimespan)
        nActualTimespan = params.nMaxActualTimespan;

    //Global retarget
    arith_uint256 bnNew;
    bnNew.SetCompact(pindexPrevAlgo->nBits);

    bnNew *= nActualTimespan;
    bnNew /= params.nAveragingTargetTimespan;

    //Per-algo retarget
    int nAdjustments = pindexPrevAlgo->nHeight + NUM_ALGOS - 1 - pindexLast->nHeight;
    if (nAdjustments > 0) {
        for (int i = 0; i < nAdjustments; i++) {
            bnNew *= 100;
            bnNew /= (100 + params.nLocalTargetAdjustment);
        }
    } else if (nAdjustments < 0) //make it easier
    {
        // Same result as repeating {bnNew *= (100 + adj); bnNew /= 100;}
        // -nAdjustments times, computed fast (see MulMod256DivSmall above).
        bnNew = MultiAlgoEasierStepsFast(bnNew, params.nLocalTargetAdjustment, -nAdjustments);
    }

    if (bnNew > UintToArith256(Params().GetConsensus().powLimit)) {
        bnNew = UintToArith256(Params().GetConsensus().powLimit);
    }

    return bnNew.GetCompact();
}

const CBlockIndex* GetLastPoSBlockIndex(const CBlockIndex* pindex)
{
    while (pindex && pindex->pprev && pindex->IsProofOfWork())
        pindex = pindex->pprev;
    return pindex;
}

unsigned int GetNextWorkRequiredPoS(const CBlockIndex* pindexLast, const Consensus::Params& params)
{
    const CBlockIndex* pindexPrev = GetLastPoSBlockIndex(pindexLast);
    if (!pindexPrev->pprev)
        return UintToArith256(params.posLimit).GetCompact();

    const CBlockIndex* pindexPrevPrev = GetLastPoSBlockIndex(pindexPrev->pprev);
    if (!pindexPrevPrev->pprev)
        return UintToArith256(params.posLimit).GetCompact();

    int64_t nActualSpacing = pindexPrev->GetBlockTime() - pindexPrevPrev->GetBlockTime();

    arith_uint256 bnNew;
    bnNew.SetCompact(pindexPrev->nBits);
    int64_t nInterval = params.nPosTargetTimespan / params.nPosTargetSpacing;
    bnNew *= ((nInterval - 1) * params.nPosTargetSpacing + nActualSpacing + nActualSpacing);
    bnNew /= ((nInterval + 1) * params.nPosTargetSpacing);

    if (bnNew > UintToArith256(params.posLimit))
        bnNew = UintToArith256(params.posLimit);

    return bnNew.GetCompact();
}

unsigned int GetNextWorkRequired(const CBlockIndex* pindexLast, const CBlockHeader *pblock, bool fProofOfStake, const Consensus::Params& params)
{
    // Networks with retargeting turned off (only regtest) keep the starting PoW
    // difficulty forever. The multi-algo rules below never checked this setting,
    // so regtest difficulty went up after ~60 fast blocks and the test framework
    // could not mine its 200-block starter chain. PoS keeps its own retarget:
    // at the PoS limit the stake kernel target (target x coin value) overflows
    // and no stake would ever be found.
    if (params.fPowNoRetargeting && !fProofOfStake) {
        return UintToArith256(params.powLimit).GetCompact();
    }

    // legacy
    int nHeight = pindexLast->nHeight + 1;
    if (nHeight < params.nMultiAlgoStartBlock) {
        return GetNextWorkRequiredLegacy(pindexLast, pblock, params);
    }

    // multialgorithm
    if (!fProofOfStake) {
        int algoNum = GetAlgo(pblock->nVersion);
        return GetNextWorkRequiredMultiAlgo(pindexLast, pblock, params, algoNum);
    }

    // proofofstake
    return GetNextWorkRequiredPoS(pindexLast, params);
}

// Check that on difficulty adjustments, the new difficulty does not increase
// or decrease beyond the permitted limits.
bool PermittedDifficultyTransition(const Consensus::Params& params, int64_t height, uint32_t old_nbits, uint32_t new_nbits)
{
    if (params.fPowAllowMinDifficultyBlocks) return true;

       // At block 150,000 we switched to a new diff retarget algorithm
       // This invalidates BTC-style transition rules, so skip the check
   if (height >= 150000) {
    return true;
   }

    
    if (height % params.DifficultyAdjustmentInterval() == 0) {
        int64_t smallest_timespan = params.nPowTargetTimespan/4;
        int64_t largest_timespan = params.nPowTargetTimespan*4;

        const arith_uint256 pow_limit = UintToArith256(params.powLimit);
        arith_uint256 observed_new_target;
        observed_new_target.SetCompact(new_nbits);

        // Calculate the largest difficulty value possible:
        arith_uint256 largest_difficulty_target;
        largest_difficulty_target.SetCompact(old_nbits);
        largest_difficulty_target *= largest_timespan;
        largest_difficulty_target /= params.nPowTargetTimespan;

        if (largest_difficulty_target > pow_limit) {
            largest_difficulty_target = pow_limit;
        }

        // Round and then compare this new calculated value to what is
        // observed.
        arith_uint256 maximum_new_target;
        maximum_new_target.SetCompact(largest_difficulty_target.GetCompact());
        if (maximum_new_target < observed_new_target) return false;

        // Calculate the smallest difficulty value possible:
        arith_uint256 smallest_difficulty_target;
        smallest_difficulty_target.SetCompact(old_nbits);
        smallest_difficulty_target *= smallest_timespan;
        smallest_difficulty_target /= params.nPowTargetTimespan;

        if (smallest_difficulty_target > pow_limit) {
            smallest_difficulty_target = pow_limit;
        }

        // Round and then compare this new calculated value to what is
        // observed.
        arith_uint256 minimum_new_target;
        minimum_new_target.SetCompact(smallest_difficulty_target.GetCompact());
        if (minimum_new_target > observed_new_target) return false;
    } else if (old_nbits != new_nbits) {
        return false;
    }
    return true;
}

#include <sync.h>
#include <map>

static std::map<uint256, bool> mapPoWValid;
static GlobalMutex cs_pow;

bool CheckProofOfWork(uint256 hash, unsigned int nBits, const Consensus::Params& params)
{
    {
        LOCK(cs_pow);
        auto it = mapPoWValid.find(hash);
        if (it != mapPoWValid.end() && it->second) {
            return true;
        }
    }

    bool fNegative;
    bool fOverflow;
    arith_uint256 bnTarget;

    bnTarget.SetCompact(nBits, &fNegative, &fOverflow);

    // Check range
    if (fNegative || bnTarget == 0 || fOverflow || bnTarget > UintToArith256(params.powLimit))
        return false;

    // Check proof of work matches claimed amount
    if (UintToArith256(hash) > bnTarget)
        return false;

    {
        LOCK(cs_pow);
        mapPoWValid[hash] = true;
    }

    return true;
}
