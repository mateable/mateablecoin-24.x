// Copyright (c) 2027 The MateableCoin developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <node/blockfees.h>

#include <chain.h>
#include <consensus/consensus.h>
#include <consensus/validation.h>
#include <node/blockstorage.h>
#include <policy/fees.h>
#include <policy/policy.h>
#include <primitives/block.h>
#include <sync.h>
#include <txmempool.h>
#include <undo.h>
#include <validation.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace node {

namespace {

bool IsBusy(int64_t weight)
{
    return weight * 100 > int64_t{MAX_BLOCK_WEIGHT} * BLOCKFEE_BUSY_PERCENT;
}

/** Per-block stats are cached by block hash, so only new blocks are read from disk. */
Mutex g_blockfee_mutex;
std::map<uint256, BlockFeeStats> g_blockfee_cache GUARDED_BY(g_blockfee_mutex);

std::optional<BlockFeeStats> ReadBlockFeeStats(const CBlockIndex* pindex, const Consensus::Params& params)
{
    CBlock block;
    if (!ReadBlockFromDisk(block, pindex, params)) return std::nullopt;

    BlockFeeStats stats;
    stats.weight = GetBlockWeight(block);
    if (!IsBusy(stats.weight)) return stats;

    // Busy block: work out what its ordinary transactions paid (needs the spent coins from undo data).
    CBlockUndo undo;
    if (!UndoReadFromDisk(undo, pindex)) return stats;

    std::vector<CFeeRate> rates;
    for (size_t i = 1; i < block.vtx.size(); ++i) {
        const CTransaction& tx = *block.vtx[i];
        if (i - 1 >= undo.vtxundo.size()) break;
        if (tx.IsCoinStake()) continue; // the staker's own reward, not a fee-paying transaction
        CAmount in{0};
        for (const Coin& coin : undo.vtxundo[i - 1].vprevout) in += coin.out.nValue;
        const CAmount fee{in - tx.GetValueOut()};
        if (!MoneyRange(fee)) continue;
        rates.emplace_back(fee, GetVirtualTransactionSize(tx));
    }
    if (!rates.empty()) {
        std::sort(rates.begin(), rates.end());
        stats.low_feerate = rates[rates.size() / 10]; // cheapest 10%, ignores a few odd zero-fee miner transactions
    }
    return stats;
}

} // namespace

CFeeRate EstimateFromBlockStats(const std::vector<BlockFeeStats>& stats,
                                const std::optional<CFeeRate>& mempool_feerate,
                                const CFeeRate& min_feerate,
                                int conf_target, bool conservative)
{
    CFeeRate estimate{min_feerate};

    int busy{0};
    std::vector<CFeeRate> busy_rates;
    for (const BlockFeeStats& s : stats) {
        if (!IsBusy(s.weight)) continue;
        ++busy;
        if (s.low_feerate) busy_rates.push_back(*s.low_feerate);
    }

    const bool quiet{busy * 100 <= int64_t(stats.size()) * BLOCKFEE_QUIET_PERCENT};
    if (!quiet && !busy_rates.empty()) {
        // Shorter targets need a fee that made it into more of the busy blocks.
        std::sort(busy_rates.begin(), busy_rates.end());
        double q{std::min(0.9, 0.5 + 0.8 / std::max(1, conf_target))};
        if (conservative) q = std::min(0.95, q + 0.1);
        const size_t idx{static_cast<size_t>(std::ceil(q * (busy_rates.size() - 1)))};
        estimate = std::max(estimate, busy_rates[std::min(idx, busy_rates.size() - 1)]);
    }

    if (mempool_feerate) estimate = std::max(estimate, *mempool_feerate);
    return estimate;
}

std::optional<CFeeRate> MempoolBacklogFeeRate(const CTxMemPool& mempool, int conf_target)
{
    // Room in the next conf_target blocks, in virtual bytes.
    const int64_t room{int64_t{std::max(1, conf_target)} * MAX_BLOCK_WEIGHT / WITNESS_SCALE_FACTOR};
    int64_t ahead{0};
    LOCK(mempool.cs);
    const auto& by_score = mempool.mapTx.get<ancestor_score>();
    for (auto it = by_score.begin(); it != by_score.end(); ++it) { // best-paying first, as miners pick them
        ahead += it->GetTxSize();
        if (ahead > room) {
            const CFeeRate last_in{it->GetModFeesWithAncestors(), static_cast<uint32_t>(it->GetSizeWithAncestors())};
            return CFeeRate{last_in.GetFeePerK() + 1};
        }
    }
    return std::nullopt; // everything waiting fits: no backlog
}

std::optional<CFeeRate> EstimateFeeFromChain(ChainstateManager& chainman, const CTxMemPool* mempool,
                                             int conf_target, bool conservative)
{
    std::vector<const CBlockIndex*> window;
    {
        LOCK(cs_main);
        for (const CBlockIndex* p = chainman.ActiveChain().Tip(); p && p->nHeight > 0 && int(window.size()) < BLOCKFEE_WINDOW; p = p->pprev) {
            window.push_back(p);
        }
    }
    if (window.empty()) return std::nullopt;
    std::reverse(window.begin(), window.end());

    std::vector<BlockFeeStats> stats;
    stats.reserve(window.size());
    {
        LOCK(g_blockfee_mutex);
        std::set<uint256> keep;
        for (const CBlockIndex* pindex : window) {
            const uint256 hash{pindex->GetBlockHash()};
            keep.insert(hash);
            auto it = g_blockfee_cache.find(hash);
            if (it == g_blockfee_cache.end()) {
                std::optional<BlockFeeStats> s{ReadBlockFeeStats(pindex, chainman.GetConsensus())};
                if (!s) continue;
                it = g_blockfee_cache.emplace(hash, *s).first;
            }
            stats.push_back(it->second);
        }
        for (auto it = g_blockfee_cache.begin(); it != g_blockfee_cache.end();) {
            it = keep.count(it->first) ? std::next(it) : g_blockfee_cache.erase(it);
        }
    }
    if (stats.empty()) return std::nullopt;

    CFeeRate min_feerate{DEFAULT_MIN_RELAY_TX_FEE};
    std::optional<CFeeRate> backlog;
    if (mempool) {
        min_feerate = std::max(mempool->GetMinFee(), mempool->m_min_relay_feerate);
        backlog = MempoolBacklogFeeRate(*mempool, conf_target);
    }
    return EstimateFromBlockStats(stats, backlog, min_feerate, conf_target, conservative);
}

CFeeRate EstimateSmartFeeWithBlocks(CBlockPolicyEstimator* fee_estimator, ChainstateManager* chainman,
                                    const CTxMemPool* mempool, int conf_target,
                                    FeeCalculation* calc, bool conservative)
{
    FeeCalculation local_calc;
    FeeCalculation* c{calc ? calc : &local_calc};
    const CFeeRate smart{fee_estimator ? fee_estimator->estimateSmartFee(conf_target, c, conservative) : CFeeRate{0}};
    if (!chainman) return smart;

    const std::optional<CFeeRate> from_blocks{EstimateFeeFromChain(*chainman, mempool, conf_target, conservative)};
    if (!from_blocks) return smart;

    if (smart == CFeeRate{0} || *from_blocks > smart) {
        c->reason = FeeReason::RECENT_BLOCKS;
        c->desiredTarget = conf_target;
        c->returnedTarget = std::max(conf_target, 2);
        return *from_blocks;
    }
    return smart;
}

} // namespace node
