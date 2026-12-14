// Copyright (c) 2022 The Mateablecoin Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <multialgo.h>

#include <chain.h>
#include <crypto/common.h>
#include <sync.h>
#include <util/system.h>

#include <array>
#include <cassert>
#include <unordered_map>

#include <boost/algorithm/string.hpp>

int defaultAlgo;

int GetAlgoWorkFactor(int height, int algo, const Consensus::Params& params)
{
    if (height < params.nMultiAlgoStartBlock) {
        return 1;
    }

    switch (algo) {
    case ALGO_SCRYPT:
    case ALGO_YESCRYPT:
    case ALGO_WHIRLPOOL:
    case ALGO_GHOSTRIDER:
    case ALGO_BALLOON:
        return 1;
    default:
        return 1;
    }
}

int GetVersionForAlgo(int algo)
{
    switch (algo) {
    case ALGO_SCRYPT:
        return BLOCK_VERSION_SCRYPT;
    case ALGO_YESCRYPT:
        return BLOCK_VERSION_YESCRYPT;
    case ALGO_WHIRLPOOL:
        return BLOCK_VERSION_WHIRLPOOL;
    case ALGO_GHOSTRIDER:
        return BLOCK_VERSION_GHOSTRIDER;
    case ALGO_BALLOON:
        return BLOCK_VERSION_BALLOON;
    }
    return 0;
}

int GetAlgo(int nVersion)
{
    switch (nVersion & BLOCK_VERSION_ALGO) {
    case BLOCK_VERSION_SCRYPT:
        return ALGO_SCRYPT;
    case BLOCK_VERSION_YESCRYPT:
        return ALGO_YESCRYPT;
    case BLOCK_VERSION_WHIRLPOOL:
        return ALGO_WHIRLPOOL;
    case BLOCK_VERSION_GHOSTRIDER:
        return ALGO_GHOSTRIDER;
    case BLOCK_VERSION_BALLOON:
        return ALGO_BALLOON;
    }
    return ALGO_UNKNOWN;
}

std::string GetAlgoName(int algo)
{
    switch (algo) {
    case ALGO_SCRYPT:
        return std::string("scrypt");
    case ALGO_YESCRYPT:
        return std::string("yescrypt");
    case ALGO_WHIRLPOOL:
        return std::string("whirlpool");
    case ALGO_GHOSTRIDER:
        return std::string("ghostrider");
    case ALGO_BALLOON:
        return std::string("balloon");
    }
    return std::string("unknown");
}

int MatchAlgoName(std::string userAlgo)
{
    for (unsigned int i = 0; i < NUM_ALGOS; i++) {
        if (boost::to_lower_copy(userAlgo.substr(0,6)) == boost::to_lower_copy(GetAlgoName(i).substr(0,6))) {
            return i;
        }
    }

    return ALGO_SCRYPT;
}

int GetAlgoByIndex(const CBlockIndex* pindex)
{
    return GetAlgo(pindex->GetBlockHeader().nVersion);
}

std::string GetAlgoNameByIndex(const CBlockIndex* pindex)
{
    if (pindex->IsProofOfStake()) return std::string("pos");
    return GetAlgoName(GetAlgo(pindex->GetBlockHeader().nVersion));
}

bool IsAlgoActive(const CBlockIndex* pindexPrev, int algo, const Consensus::Params& params)
{
    if (!pindexPrev) {
        return algo == ALGO_SCRYPT;
    }

    const int nHeight = pindexPrev->nHeight + 1;
    if (nHeight < params.nMultiAlgoStartBlock) {
        return algo == ALGO_SCRYPT;
    }

    return true;
}

unsigned int InitialDifficulty(int algo, const Consensus::Params& params)
{
    return UintToArith256(params.powLimit).GetCompact();
}

static bool IsBlockOfAlgo(const CBlockIndex* pindex, int algo, const Consensus::Params& params)
{
    if (pindex->IsProofOfStake())
        return false;
    if (GetAlgoByIndex(pindex) != algo)
        return false;
    // ignore special min-difficulty testnet blocks
    if (params.fPowAllowMinDifficultyBlocks && pindex->pprev && pindex->nTime > pindex->pprev->nTime + params.nPowTargetSpacing * 2)
        return false;
    return true;
}

namespace {
// Local copy of CBlockIndex::GetAncestor()'s skip-list walk. multialgo.cpp is
// part of libmateable_consensus, which mateable-tx and mateable-util link
// without chain.cpp, so calling CBlockIndex::GetAncestor() here leaves those
// tools with an undefined reference. Same algorithm, same result.
int InvertLowestOne(int n) { return n & (n - 1); }
int GetSkipHeight(int height)
{
    if (height < 2) return 0;
    return (height & 1) ? InvertLowestOne(InvertLowestOne(height - 1)) + 1 : InvertLowestOne(height);
}
const CBlockIndex* AncestorAtHeight(const CBlockIndex* pindex, int height)
{
    if (!pindex || height > pindex->nHeight || height < 0) return nullptr;
    const CBlockIndex* pindexWalk = pindex;
    int heightWalk = pindex->nHeight;
    while (heightWalk > height) {
        int heightSkip = GetSkipHeight(heightWalk);
        int heightSkipPrev = GetSkipHeight(heightWalk - 1);
        if (pindexWalk->pskip != nullptr &&
            (heightSkip == height ||
             (heightSkip > height && !(heightSkipPrev < heightSkip - 2 &&
                                       heightSkipPrev >= height)))) {
            pindexWalk = pindexWalk->pskip;
            heightWalk = heightSkip;
        } else {
            assert(pindexWalk->pprev);
            pindexWalk = pindexWalk->pprev;
            heightWalk--;
        }
    }
    return pindexWalk;
}

struct AlgoCacheHasher {
    size_t operator()(const uint256& hash) const { return ReadLE64(hash.begin()); }
};

// Memo of GetLastBlockIndexForAlgo answers: block hash -> height of the last
// block of that algo at or before it (-1 = none). Without it, an algo that is
// rarely mined (balloon, ghostrider) makes every lookup walk back through the
// whole chain, and GetBlockProof() does that lookup for every algo on every
// header, so header sync and catch-up slow to ~100+ ms per header. Results
// are stored by hash and resolved with a skip-list ancestor walk, so no pointers are kept
// and the answer is always identical to the uncached walk.
#ifndef BUILD_BITCOIN_INTERNAL
constexpr size_t ALGO_CACHE_MAX_ENTRIES = 100000;
Mutex g_algo_cache_mutex;
const Consensus::Params* g_algo_cache_params GUARDED_BY(g_algo_cache_mutex){nullptr};
std::array<std::unordered_map<uint256, int, AlgoCacheHasher>, NUM_ALGOS> g_algo_cache GUARDED_BY(g_algo_cache_mutex);
#endif // BUILD_BITCOIN_INTERNAL
} // namespace

const CBlockIndex* GetLastBlockIndexForAlgo(const CBlockIndex* pindex, int algo, const Consensus::Params& params)
{
#ifdef BUILD_BITCOIN_INTERNAL
    // libbitcoinconsensus (the standalone script verification library) never
    // looks up blocks by algo, but compiles this file. Keep it free of the
    // cache's mutex there: a mutex in that DLL does not link on Windows
    // (mingw winpthread import mismatch). Same answer, just uncached.
    const bool no_cache = true;
#else
    const bool no_cache = false;
#endif
    if (no_cache || algo < 0 || algo >= NUM_ALGOS) {
        for (; pindex; pindex = pindex->pprev) {
            if (IsBlockOfAlgo(pindex, algo, params))
                return pindex;
        }
        return nullptr;
    }

#ifndef BUILD_BITCOIN_INTERNAL
    LOCK(g_algo_cache_mutex);
    if (g_algo_cache_params != &params) {
        for (auto& m : g_algo_cache) m.clear();
        g_algo_cache_params = &params;
    }
    auto& cache = g_algo_cache[algo];

    const CBlockIndex* const pstart = pindex;
    const CBlockIndex* result = nullptr;
    for (; pindex; pindex = pindex->pprev) {
        if (pindex->phashBlock) {
            auto it = cache.find(pindex->GetBlockHash());
            if (it != cache.end()) {
                result = it->second < 0 ? nullptr : AncestorAtHeight(pindex, it->second);
                break;
            }
        }
        if (IsBlockOfAlgo(pindex, algo, params)) {
            result = pindex;
            break;
        }
    }

    // Only cache real block-index entries (temporary CBlockIndex objects built
    // from bare headers have no hash).
    if (pstart && pstart->phashBlock) {
        if (cache.size() >= ALGO_CACHE_MAX_ENTRIES) cache.clear();
        cache[pstart->GetBlockHash()] = result ? result->nHeight : -1;
    }
    return result;
#endif // BUILD_BITCOIN_INTERNAL
}
