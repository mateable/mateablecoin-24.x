#include <qt/stakinginfo.h>

#include <arith_uint256.h>
#include <chainparams.h>
#include <node/context.h>
#include <pos/minter.h>
#include <pos/pos.h>
#include <wallet/transaction.h>
#include <algorithm>
#include <pow.h>
#include <sync.h>
#include <validation.h>
#include <wallet/receive.h>
#include <wallet/wallet.h>

#include <QObject>
#include <QString>

#include <cmath>
#include <set>
#include <utility>

bool GetStakingEligibleBalanceAndETA(wallet::CWallet* pwallet, CAmount& eligible, int64_t& etaSeconds)
{
    eligible = 0;
    etaSeconds = 0;
    if (!pwallet) return false;

    CAmount nBalance = wallet::GetSpendableBalance(*pwallet);
    std::set<std::pair<const wallet::CWalletTx*, unsigned int>> setCoins;
    SelectCoinsForStaking(pwallet, nBalance - pwallet->nReserveBalance, setCoins, eligible);
    if (eligible <= 0) return false;

    node::NodeContext* node_ctx = pwallet->chain().context();
    if (!node_ctx || !node_ctx->chainman) return false;

    unsigned int nBitsPoS;
    {
        LOCK(cs_main);
        const CBlockIndex* pindex = node_ctx->chainman->ActiveChain().Tip();
        nBitsPoS = GetNextWorkRequiredPoS(pindex, node_ctx->chainman->GetConsensus());
    }

    arith_uint256 bnTarget;
    bnTarget.SetCompact(nBitsPoS);
    arith_uint256 bnWeight(eligible);
    arith_uint256 bnWeightedTarget = bnTarget * bnWeight;
    double dProbability = bnWeightedTarget.getdouble() / std::pow(2.0, 256);
    if (dProbability <= 0) return false;

    double dAttemptIntervalSeconds = (double)(Params().GetStakeTimestampMask() + 1);
    etaSeconds = (int64_t)(dAttemptIntervalSeconds / dProbability);
    return true;
}

bool GetNetStakingStats(wallet::CWallet* pwallet, NetStakingStats& out)
{
    out = NetStakingStats{};
    if (!pwallet) return false;
    node::NodeContext* node_ctx = pwallet->chain().context();
    if (!node_ctx || !node_ctx->chainman) return false;
    LOCK(cs_main);
    CBlockIndex* tip = node_ctx->chainman->ActiveChain().Tip();
    if (!tip) return false;
    out.height = tip->nHeight;
    out.net_weight = GetPoSKernelPS(tip);
    out.reward = GetBlockSubsidy(tip->nHeight + 1, node_ctx->chainman->GetConsensus());
    const int64_t since = (int64_t)tip->GetBlockTime() - 86400;
    int pos = 0;
    for (const CBlockIndex* p = tip; p && p->GetBlockTime() >= since; p = p->pprev) {
        if (p->IsProofOfStake()) ++pos;
    }
    out.pos_blocks_day = pos;
    return true;
}

std::vector<WalletStake> GetRecentStakes(wallet::CWallet* pwallet, size_t max_count)
{
    std::vector<WalletStake> v;
    if (!pwallet) return v;
    LOCK(pwallet->cs_wallet);
    for (const auto& it : pwallet->mapWallet) {
        const wallet::CWalletTx& wtx = it.second;
        if (!wtx.IsCoinStake()) continue;
        const int depth = pwallet->GetTxDepthInMainChain(wtx);
        if (depth <= 0) continue;
        const CAmount reward = wallet::CachedTxGetCredit(*pwallet, wtx, wallet::ISMINE_ALL) - wallet::CachedTxGetDebit(*pwallet, wtx, wallet::ISMINE_ALL);
        if (reward <= 0) continue;
        v.push_back({wtx.GetTxTime(), reward, depth});
    }
    std::sort(v.begin(), v.end(), [](const WalletStake& a, const WalletStake& b) { return a.time > b.time; });
    if (v.size() > max_count) v.resize(max_count);
    return v;
}

QString FormatStakingETA(int64_t nSeconds)
{
    if (nSeconds <= 0) return QObject::tr("calculating…");
    int64_t days = nSeconds / 86400;
    int64_t hours = (nSeconds % 86400) / 3600;
    int64_t minutes = (nSeconds % 3600) / 60;
    if (days > 0) return QObject::tr("~%1d %2h").arg(days).arg(hours);
    if (hours > 0) return QObject::tr("~%1h %2m").arg(hours).arg(minutes);
    if (minutes > 0) return QObject::tr("~%1m").arg(minutes);
    return QObject::tr("< 1m");
}
