// Copyright (c) 2027 The MateableCoin developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <consensus/consensus.h>
#include <node/blockfees.h>
#include <test/util/setup_common.h>

#include <boost/test/unit_test.hpp>

using node::BlockFeeStats;
using node::EstimateFromBlockStats;

namespace {
constexpr int64_t QUIET_WEIGHT{2000};                 // a block with one or two transactions
constexpr int64_t BUSY_WEIGHT{MAX_BLOCK_WEIGHT * 9 / 10}; // 90% full
const CFeeRate MIN_FEE{1000};

std::vector<BlockFeeStats> Blocks(int quiet, int busy, CAmount first_rate = 2000, CAmount step = 100)
{
    std::vector<BlockFeeStats> v;
    for (int i = 0; i < quiet; ++i) v.push_back({QUIET_WEIGHT, std::nullopt});
    for (int i = 0; i < busy; ++i) v.push_back({BUSY_WEIGHT, CFeeRate{first_rate + i * step}});
    return v;
}
} // namespace

BOOST_FIXTURE_TEST_SUITE(blockfees_tests, BasicTestingSetup)

BOOST_AUTO_TEST_CASE(quiet_network_gives_minimum_fee)
{
    for (int target : {1, 2, 6, 24, 144, 1008}) {
        BOOST_CHECK(EstimateFromBlockStats(Blocks(100, 0), std::nullopt, MIN_FEE, target, false) == MIN_FEE);
        BOOST_CHECK(EstimateFromBlockStats(Blocks(100, 0), std::nullopt, MIN_FEE, target, true) == MIN_FEE);
    }
    // Up to 10% busy blocks still counts as quiet
    BOOST_CHECK(EstimateFromBlockStats(Blocks(90, 10), std::nullopt, MIN_FEE, 2, true) == MIN_FEE);
    // No blocks at all: the minimum
    BOOST_CHECK(EstimateFromBlockStats({}, std::nullopt, MIN_FEE, 6, false) == MIN_FEE);
}

BOOST_AUTO_TEST_CASE(busy_network_uses_what_blocks_paid)
{
    // 100 busy blocks whose cheapest transactions paid 2000, 2100, ... 11900 sat/kvB
    const auto busy{Blocks(0, 100)};
    const CFeeRate fast{EstimateFromBlockStats(busy, std::nullopt, MIN_FEE, 2, false)};
    const CFeeRate slow{EstimateFromBlockStats(busy, std::nullopt, MIN_FEE, 144, false)};
    const CFeeRate fast_conservative{EstimateFromBlockStats(busy, std::nullopt, MIN_FEE, 2, true)};
    BOOST_CHECK_EQUAL(fast.GetFeePerK(), 2000 + 90 * 100);  // 90th percentile for short targets
    BOOST_CHECK_EQUAL(slow.GetFeePerK(), 2000 + 51 * 100);  // about the median for long targets
    BOOST_CHECK_EQUAL(fast_conservative.GetFeePerK(), 2000 + 95 * 100);
    BOOST_CHECK(fast > slow);

    // 11% busy is no longer quiet
    BOOST_CHECK(EstimateFromBlockStats(Blocks(89, 11), std::nullopt, MIN_FEE, 6, false) > MIN_FEE);
}

BOOST_AUTO_TEST_CASE(mempool_backlog_and_minimum)
{
    // A backlog in the mempool raises the estimate even when blocks were quiet
    BOOST_CHECK(EstimateFromBlockStats(Blocks(100, 0), CFeeRate{5001}, MIN_FEE, 2, false) == CFeeRate{5001});
    // ...but a backlog cheaper than what busy blocks paid does not lower it
    BOOST_CHECK_EQUAL(EstimateFromBlockStats(Blocks(0, 100), CFeeRate{1500}, MIN_FEE, 2, false).GetFeePerK(), 11000);
    // Never below the node's minimum (e.g. a raised mempool minimum)
    BOOST_CHECK(EstimateFromBlockStats(Blocks(0, 100, 100, 1), std::nullopt, CFeeRate{3000}, 2, false) == CFeeRate{3000});
}

BOOST_AUTO_TEST_SUITE_END()
