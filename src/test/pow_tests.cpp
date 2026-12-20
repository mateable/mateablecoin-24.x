// Copyright (c) 2015-2020 The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <chain.h>
#include <chainparams.h>
#include <multialgo.h>
#include <pow.h>
#include <test/util/setup_common.h>

#include <boost/test/unit_test.hpp>

BOOST_FIXTURE_TEST_SUITE(pow_tests, BasicTestingSetup)

/* Test calculation of next difficulty target with no constraints applying */
BOOST_AUTO_TEST_CASE(get_next_work)
{
    const auto chainParams = CreateChainParams(*m_node.args, CBaseChainParams::MAIN);
    int64_t nLastRetargetTime = 1261130161; // Block #30240
    CBlockIndex pindexLast;
    pindexLast.nHeight = 32255;
    pindexLast.nTime = 1262152739;  // Block #32255
    pindexLast.nBits = 0x1d00ffff;

    // Here (and below): expected_nbits is calculated in
    // CalculateNextWorkRequired(); redoing the calculation here would be just
    // reimplementing the same code that is written in pow.cpp. Rather than
    // copy that code, we just hardcode the expected result.
    unsigned int expected_nbits = 0x1d00d86aU;
    BOOST_CHECK_EQUAL(CalculateNextWorkRequired(&pindexLast, nLastRetargetTime, chainParams->GetConsensus()), expected_nbits);
    BOOST_CHECK(PermittedDifficultyTransition(chainParams->GetConsensus(), pindexLast.nHeight+1, pindexLast.nBits, expected_nbits));
}

/* Test the constraint on the upper bound for next work */
BOOST_AUTO_TEST_CASE(get_next_work_pow_limit)
{
    const auto chainParams = CreateChainParams(*m_node.args, CBaseChainParams::MAIN);
    int64_t nLastRetargetTime = 1231006505; // Block #0
    CBlockIndex pindexLast;
    pindexLast.nHeight = 2015;
    pindexLast.nTime = 1233061996;  // Block #2015
    pindexLast.nBits = 0x1d00ffff;
    unsigned int expected_nbits = 0x1d00ffffU;
    BOOST_CHECK_EQUAL(CalculateNextWorkRequired(&pindexLast, nLastRetargetTime, chainParams->GetConsensus()), expected_nbits);
    BOOST_CHECK(PermittedDifficultyTransition(chainParams->GetConsensus(), pindexLast.nHeight+1, pindexLast.nBits, expected_nbits));
}

/* Test the constraint on the lower bound for actual time taken */
BOOST_AUTO_TEST_CASE(get_next_work_lower_limit_actual)
{
    const auto chainParams = CreateChainParams(*m_node.args, CBaseChainParams::MAIN);
    int64_t nLastRetargetTime = 1279008237; // Block #66528
    CBlockIndex pindexLast;
    pindexLast.nHeight = 68543;
    pindexLast.nTime = 1279297671;  // Block #68543
    pindexLast.nBits = 0x1c05a3f4;
    unsigned int expected_nbits = 0x1c0168fdU;
    BOOST_CHECK_EQUAL(CalculateNextWorkRequired(&pindexLast, nLastRetargetTime, chainParams->GetConsensus()), expected_nbits);
    BOOST_CHECK(PermittedDifficultyTransition(chainParams->GetConsensus(), pindexLast.nHeight+1, pindexLast.nBits, expected_nbits));
    // Test that reducing nbits further would not be a PermittedDifficultyTransition.
    unsigned int invalid_nbits = expected_nbits-1;
    BOOST_CHECK(!PermittedDifficultyTransition(chainParams->GetConsensus(), pindexLast.nHeight+1, pindexLast.nBits, invalid_nbits));
}

/* Test the constraint on the upper bound for actual time taken */
BOOST_AUTO_TEST_CASE(get_next_work_upper_limit_actual)
{
    const auto chainParams = CreateChainParams(*m_node.args, CBaseChainParams::MAIN);
    int64_t nLastRetargetTime = 1263163443; // NOTE: Not an actual block time
    CBlockIndex pindexLast;
    pindexLast.nHeight = 46367;
    pindexLast.nTime = 1269211443;  // Block #46367
    pindexLast.nBits = 0x1c387f6f;
    unsigned int expected_nbits = 0x1d00e1fdU;
    BOOST_CHECK_EQUAL(CalculateNextWorkRequired(&pindexLast, nLastRetargetTime, chainParams->GetConsensus()), expected_nbits);
    BOOST_CHECK(PermittedDifficultyTransition(chainParams->GetConsensus(), pindexLast.nHeight+1, pindexLast.nBits, expected_nbits));
    // Test that increasing nbits further would not be a PermittedDifficultyTransition.
    unsigned int invalid_nbits = expected_nbits+1;
    BOOST_CHECK(!PermittedDifficultyTransition(chainParams->GetConsensus(), pindexLast.nHeight+1, pindexLast.nBits, invalid_nbits));
}

BOOST_AUTO_TEST_CASE(CheckProofOfWork_test_negative_target)
{
    const auto consensus = CreateChainParams(*m_node.args, CBaseChainParams::MAIN)->GetConsensus();
    uint256 hash;
    unsigned int nBits;
    nBits = UintToArith256(consensus.powLimit).GetCompact(true);
    hash.SetHex("0x1");
    BOOST_CHECK(!CheckProofOfWork(hash, nBits, consensus));
}

BOOST_AUTO_TEST_CASE(CheckProofOfWork_test_overflow_target)
{
    const auto consensus = CreateChainParams(*m_node.args, CBaseChainParams::MAIN)->GetConsensus();
    uint256 hash;
    unsigned int nBits{~0x00800000U};
    hash.SetHex("0x1");
    BOOST_CHECK(!CheckProofOfWork(hash, nBits, consensus));
}

BOOST_AUTO_TEST_CASE(CheckProofOfWork_test_too_easy_target)
{
    const auto consensus = CreateChainParams(*m_node.args, CBaseChainParams::MAIN)->GetConsensus();
    uint256 hash;
    unsigned int nBits;
    arith_uint256 nBits_arith = UintToArith256(consensus.powLimit);
    nBits_arith *= 2;
    nBits = nBits_arith.GetCompact();
    hash.SetHex("0x1");
    BOOST_CHECK(!CheckProofOfWork(hash, nBits, consensus));
}

BOOST_AUTO_TEST_CASE(CheckProofOfWork_test_biger_hash_than_target)
{
    const auto consensus = CreateChainParams(*m_node.args, CBaseChainParams::MAIN)->GetConsensus();
    uint256 hash;
    unsigned int nBits;
    arith_uint256 hash_arith = UintToArith256(consensus.powLimit);
    nBits = hash_arith.GetCompact();
    hash_arith *= 2; // hash > nBits
    hash = ArithToUint256(hash_arith);
    BOOST_CHECK(!CheckProofOfWork(hash, nBits, consensus));
}

BOOST_AUTO_TEST_CASE(CheckProofOfWork_test_zero_target)
{
    const auto consensus = CreateChainParams(*m_node.args, CBaseChainParams::MAIN)->GetConsensus();
    uint256 hash;
    unsigned int nBits;
    arith_uint256 hash_arith{0};
    nBits = hash_arith.GetCompact();
    hash = ArithToUint256(hash_arith);
    BOOST_CHECK(!CheckProofOfWork(hash, nBits, consensus));
}

BOOST_AUTO_TEST_CASE(GetBlockProofEquivalentTime_test)
{
    const auto chainParams = CreateChainParams(*m_node.args, CBaseChainParams::MAIN);
    std::vector<CBlockIndex> blocks(10000);
    for (int i = 0; i < 10000; i++) {
        blocks[i].pprev = i ? &blocks[i - 1] : nullptr;
        blocks[i].nHeight = i;
        blocks[i].nTime = 1269211443 + i * chainParams->GetConsensus().nPowTargetSpacing;
        blocks[i].nBits = 0x207fffff; /* target 0x7fffff000... */
        blocks[i].nChainWork = i ? blocks[i - 1].nChainWork + GetBlockProof(blocks[i - 1], chainParams->GetConsensus()) : arith_uint256(0);
    }

    for (int j = 0; j < 1000; j++) {
        CBlockIndex *p1 = &blocks[InsecureRandRange(10000)];
        CBlockIndex *p2 = &blocks[InsecureRandRange(10000)];
        CBlockIndex *p3 = &blocks[InsecureRandRange(10000)];

        int64_t tdiff = GetBlockProofEquivalentTime(*p1, *p2, *p3, chainParams->GetConsensus());
        BOOST_CHECK_EQUAL(tdiff, p1->GetBlockTime() - p2->GetBlockTime());
    }
}

void sanity_check_chainparams(const ArgsManager& args, std::string chainName)
{
    const auto chainParams = CreateChainParams(args, chainName);
    const auto consensus = chainParams->GetConsensus();

    // hash genesis is correct
    BOOST_CHECK_EQUAL(consensus.hashGenesisBlock, chainParams->GenesisBlock().GetHash());

    // target timespan is an even multiple of spacing
    BOOST_CHECK_EQUAL(consensus.nPowTargetTimespan % consensus.nPowTargetSpacing, 0);

    // genesis nBits is positive, doesn't overflow and is lower than powLimit
    arith_uint256 pow_compact;
    bool neg, over;
    pow_compact.SetCompact(chainParams->GenesisBlock().nBits, &neg, &over);
    BOOST_CHECK(!neg && pow_compact != 0);
    BOOST_CHECK(!over);
    BOOST_CHECK(UintToArith256(consensus.powLimit) >= pow_compact);

    // check max target * 4*nPowTargetTimespan doesn't overflow -- see pow.cpp:CalculateNextWorkRequired()
    if (!consensus.fPowNoRetargeting) {
        arith_uint256 targ_max("0xFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF");
        targ_max /= consensus.nPowTargetTimespan*4;
        BOOST_CHECK(UintToArith256(consensus.powLimit) < targ_max);
    }
}

static const CBlockIndex* NaiveLastBlockIndexForAlgo(const CBlockIndex* pindex, int algo, const Consensus::Params& params)
{
    for (; pindex; pindex = pindex->pprev) {
        if (pindex->IsProofOfStake()) continue;
        if (GetAlgoByIndex(pindex) != algo) continue;
        if (params.fPowAllowMinDifficultyBlocks && pindex->pprev && pindex->nTime > pindex->pprev->nTime + params.nPowTargetSpacing * 2) continue;
        return pindex;
    }
    return nullptr;
}

static void CheckAlgoLookupMatchesNaive(const CChainParams& chainParams)
{
    const Consensus::Params& params = chainParams.GetConsensus();
    const int MAIN_LEN = 3000, FORK_AT = 2000, FORK_LEN = 600;
    std::vector<CBlockIndex> blocks(MAIN_LEN + FORK_LEN);
    std::vector<uint256> hashes(blocks.size());
    const int versions[] = {BLOCK_VERSION_SCRYPT, BLOCK_VERSION_YESCRYPT, BLOCK_VERSION_WHIRLPOOL};
    for (size_t i = 0; i < blocks.size(); i++) {
        CBlockIndex& b = blocks[i];
        const bool fork = i >= (size_t)MAIN_LEN;
        if (i == 0) {
            b.pprev = nullptr; b.nHeight = 0;
        } else if (i == (size_t)MAIN_LEN) {
            b.pprev = &blocks[FORK_AT]; b.nHeight = FORK_AT + 1;
        } else {
            b.pprev = &blocks[i - 1]; b.nHeight = b.pprev->nHeight + 1;
        }
        const int h = b.nHeight;
        // balloon only at 5 (main) and in the fork once; ghostrider rare; ~1/3 PoS
        if (h == 5 || (fork && i == (size_t)MAIN_LEN + 300)) b.nVersion = BLOCK_VERSION_BALLOON;
        else if (h % 997 == 0) b.nVersion = BLOCK_VERSION_GHOSTRIDER;
        else b.nVersion = versions[InsecureRandRange(3)];
        b.nNonce = InsecureRandRange(3) == 0 ? 0 : 1 + InsecureRandRange(1000);
        b.nTime = (b.pprev ? b.pprev->nTime : 1000000) + (InsecureRandRange(10) == 0 ? params.nPowTargetSpacing * 3 : 30);
        hashes[i] = InsecureRand256();
        b.phashBlock = &hashes[i];
        b.BuildSkip();
    }
    // sequential (header-sync order), then random order, then the fork
    for (int pass = 0; pass < 2; pass++) {
        for (size_t n = 0; n < blocks.size(); n++) {
            const size_t i = pass == 0 ? n : InsecureRandRange(blocks.size());
            for (int algo = 0; algo < NUM_ALGOS; algo++) {
                BOOST_CHECK(GetLastBlockIndexForAlgo(&blocks[i], algo, params) == NaiveLastBlockIndexForAlgo(&blocks[i], algo, params));
            }
        }
    }
    // a temporary index with no hash (as headerssync builds) must still be answered correctly
    CBlockIndex tmp;
    tmp.pprev = &blocks[MAIN_LEN - 1]; tmp.nHeight = MAIN_LEN; tmp.nVersion = BLOCK_VERSION_SCRYPT; tmp.nNonce = 1; tmp.nTime = blocks[MAIN_LEN - 1].nTime + 30;
    for (int algo = 0; algo < NUM_ALGOS; algo++) {
        BOOST_CHECK(GetLastBlockIndexForAlgo(&tmp, algo, params) == NaiveLastBlockIndexForAlgo(&tmp, algo, params));
    }
}

BOOST_AUTO_TEST_CASE(last_block_index_for_algo_cache)
{
    CheckAlgoLookupMatchesNaive(*CreateChainParams(*m_node.args, CBaseChainParams::MAIN));
    CheckAlgoLookupMatchesNaive(*CreateChainParams(*m_node.args, CBaseChainParams::TESTNET));
}

BOOST_AUTO_TEST_CASE(multialgo_easier_steps_fast_matches_naive)
{
    // The fast retarget loop must be bit-for-bit identical to the original
    // {bn *= 100+adj; bn /= 100;} loop, including modulo-2^256 wrap-around,
    // for any start value, step count and memo access order.
    auto rand256 = []() -> arith_uint256 {
        arith_uint256 r = UintToArith256(InsecureRand256());
        switch (InsecureRandRange(4)) {
        case 0: return r >> 20;          // ~powLimit-sized (typical)
        case 1: return r;                // huge: wraps almost immediately
        case 2: return r >> 200;         // small
        default: return arith_uint256(InsecureRandRange(30)); // tiny incl. fixed points
        }
    };
    for (int adj : {4, 0, 1, 8}) {
        for (int t = 0; t < 120; t++) {
            const arith_uint256 start = rand256();
            const int steps = InsecureRandRange(2500);
            BOOST_CHECK(MultiAlgoEasierStepsFast(start, adj, steps) == MultiAlgoEasierStepsNaive(start, adj, steps));
        }
        // long gaps like real rarely-mined algos (thousands of steps, many wraps)
        for (int t = 0; t < 4; t++) {
            const arith_uint256 start = rand256();
            const int steps = 15000 + InsecureRandRange(10000);
            BOOST_CHECK(MultiAlgoEasierStepsFast(start, adj, steps) == MultiAlgoEasierStepsNaive(start, adj, steps));
        }
        // memo continuation: increasing, repeated and decreasing step counts on the same start
        const arith_uint256 start = rand256() >> 20;
        for (int steps : {10, 11, 500, 499, 1500, 3, 1500, 2600, 0}) {
            BOOST_CHECK(MultiAlgoEasierStepsFast(start, adj, steps) == MultiAlgoEasierStepsNaive(start, adj, steps));
        }
    }
}

BOOST_AUTO_TEST_CASE(ChainParams_MAIN_sanity)
{
    sanity_check_chainparams(*m_node.args, CBaseChainParams::MAIN);
}

BOOST_AUTO_TEST_CASE(ChainParams_REGTEST_sanity)
{
    sanity_check_chainparams(*m_node.args, CBaseChainParams::REGTEST);
}

BOOST_AUTO_TEST_CASE(ChainParams_TESTNET_sanity)
{
    sanity_check_chainparams(*m_node.args, CBaseChainParams::TESTNET);
}

BOOST_AUTO_TEST_CASE(ChainParams_SIGNET_sanity)
{
    sanity_check_chainparams(*m_node.args, CBaseChainParams::SIGNET);
}

BOOST_AUTO_TEST_SUITE_END()
