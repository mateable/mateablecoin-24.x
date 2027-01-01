#ifndef BITCOIN_QT_STAKINGINFO_H
#define BITCOIN_QT_STAKINGINFO_H

#include <consensus/amount.h>
#include <cstdint>
#include <vector>

class QString;

namespace wallet {
class CWallet;
} // namespace wallet

/**
 * Computes a wallet's current stake-eligible balance and a rough estimate of
 * expected time (in seconds) until it finds its next stake, using the exact
 * same target arithmetic as the consensus kernel check (CheckStakeKernelHash).
 * Shared by the staking status bar tooltip and the Overview page so both stay
 * in sync instead of duplicating this math.
 *
 * Returns false if there is no stake-eligible balance (eligible/etaSeconds
 * are still set to 0 in that case, not left uninitialized).
 */
bool GetStakingEligibleBalanceAndETA(wallet::CWallet* pwallet, CAmount& eligible, int64_t& etaSeconds);

/** Network-wide staking numbers for the Staking tab. */
struct NetStakingStats {
    double net_weight{0};      //!< coins staking network-wide (same as getstakinginfo netstakeweight)
    CAmount reward{0};         //!< reward of the next block
    double pos_blocks_day{0};  //!< PoS blocks in the last 24 hours
    int height{0};
};
bool GetNetStakingStats(wallet::CWallet* pwallet, NetStakingStats& out);

/** One staking reward this wallet earned. */
struct WalletStake {
    int64_t time{0};
    CAmount amount{0};
    int depth{0};
};
/** The wallet's most recent stakes, newest first. */
std::vector<WalletStake> GetRecentStakes(wallet::CWallet* pwallet, size_t max_count);

/** Formats a staking ETA (seconds) into a short human-readable string, e.g. "~2h 14m". */
QString FormatStakingETA(int64_t nSeconds);

#endif // BITCOIN_QT_STAKINGINFO_H
