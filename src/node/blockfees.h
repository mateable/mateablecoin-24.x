// Copyright (c) 2027 The MateableCoin developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_NODE_BLOCKFEES_H
#define BITCOIN_NODE_BLOCKFEES_H

#include <policy/feerate.h>

#include <cstdint>
#include <optional>
#include <vector>

class CBlockPolicyEstimator;
class ChainstateManager;
class CTxMemPool;
struct FeeCalculation;

/**
 * Fee estimation from recent blocks (MateableCoin).
 *
 * Bitcoin Core's estimator only learns from transactions this node saw in its
 * own mempool and then watched confirm. MateableCoin blocks come every ~30
 * seconds and usually carry only a few transactions, so a freshly started
 * wallet has nothing to learn from and falls back to -fallbackfee.
 *
 * This estimator reads the blocks already stored on disk instead:
 *  - if recent blocks had plenty of room, the minimum relay fee is enough;
 *  - if recent blocks were busy, it recommends what the cheapest transactions
 *    in those blocks actually paid;
 *  - a mempool backlog larger than the target allows raises the estimate too.
 * It only changes the fee a wallet suggests; block validity is not affected.
 */
namespace node {

/** Blocks looked at (about 50 minutes at MateableCoin's block interval). */
static constexpr int BLOCKFEE_WINDOW{100};
/** A block counts as busy when it uses more than this share of the weight limit (percent). */
static constexpr int BLOCKFEE_BUSY_PERCENT{50};
/** The network counts as quiet when at most this share of the window was busy (percent). */
static constexpr int BLOCKFEE_QUIET_PERCENT{10};

/** What one block tells us about fees. */
struct BlockFeeStats {
    int64_t weight{0};
    /** Cheapest-10% fee rate of the ordinary transactions in the block (only filled for busy blocks). */
    std::optional<CFeeRate> low_feerate;
};

/**
 * Pure estimate from per-block stats (newest last) and the mempool backlog estimate.
 * Returns the fee rate to pay, never below min_feerate.
 */
CFeeRate EstimateFromBlockStats(const std::vector<BlockFeeStats>& stats,
                                const std::optional<CFeeRate>& mempool_feerate,
                                const CFeeRate& min_feerate,
                                int conf_target, bool conservative);

/** Fee rate a new transaction must beat to fit within conf_target blocks of the current mempool, if there is a backlog. */
std::optional<CFeeRate> MempoolBacklogFeeRate(const CTxMemPool& mempool, int conf_target);

/** Estimate from the last BLOCKFEE_WINDOW blocks of the active chain plus the mempool. */
std::optional<CFeeRate> EstimateFeeFromChain(ChainstateManager& chainman, const CTxMemPool* mempool,
                                             int conf_target, bool conservative);

/**
 * Bitcoin Core's estimator combined with the block-based estimate: the higher of the
 * two, or the block-based one alone when the normal estimator has no data yet.
 * Returns CFeeRate(0) only when neither can produce an estimate.
 */
CFeeRate EstimateSmartFeeWithBlocks(CBlockPolicyEstimator* fee_estimator, ChainstateManager* chainman,
                                    const CTxMemPool* mempool, int conf_target,
                                    FeeCalculation* calc, bool conservative);

} // namespace node

#endif // BITCOIN_NODE_BLOCKFEES_H
