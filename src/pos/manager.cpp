// Copyright (c) 2023 The Mateable Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <pos/manager.h>

#include <util/system.h>
#include <wallet/context.h>
#include <wallet/wallet.h>

#include <set>

// the wallets the running staker was started with
static std::set<const wallet::CWallet*> LoadedWalletSet(wallet::WalletContext& wallet_context)
{
    std::set<const wallet::CWallet*> s;
    for (const auto& w : wallet::GetWallets(wallet_context)) s.insert(w.get());
    return s;
}

std::atomic<bool> fStakerRunning{false};
// what the user asked for last; the handler moves the staker to this state. Using one
// "wanted" flag (not separate start/stop requests) means a quick off/on can't lose the "on".
static std::atomic<bool> g_staker_wanted{false};

static std::atomic<bool> g_gui_override{false};

bool StakingAllowed() {
    // -staking=0 disallows staking on a node without a window; in the wallet window the user's
    // Enable Staking click overrides it (there -staking=0 only means "don't start automatically")
    return g_gui_override || gArgs.GetBoolArg("-staking", true);
}

void stakeman_allow_from_gui() {
    g_gui_override = true;
}

// signal stake thread start
void stakeman_request_start() {
    if (!StakingAllowed()) return; // nothing would stake; don't report staking as running
    g_staker_wanted = true;
}

// signal stake thread stop
void stakeman_request_stop() {
    g_staker_wanted = false;
}

// stake thread handler
void *stakeman_handler(wallet::WalletContext& wallet_context, ChainstateManager& chainman, CConnman* connman)
{
    std::set<const wallet::CWallet*> staked_wallets;
    while (!ShutdownRequested())
    {
        const bool wanted = g_staker_wanted;
        if (fStakerRunning && !wanted) {
            StopThreadStakeMiner();
            fStakerRunning = false;
            staked_wallets.clear();
            LogPrint(BCLog::POS, "Stopped staking thread\n");
        } else if (!fStakerRunning && wanted) {
            staked_wallets = LoadedWalletSet(wallet_context);
            StartThreadStakeMiner(wallet_context, chainman, connman);
            fStakerRunning = true;
            LogPrint(BCLog::POS, "Started staking thread\n");
        } else if (fStakerRunning && LoadedWalletSet(wallet_context) != staked_wallets) {
            // a wallet was created, loaded or unloaded: restart the staker with the current
            // wallets (also lets an unloading wallet go, the staker holds a reference to it)
            StopThreadStakeMiner();
            staked_wallets = LoadedWalletSet(wallet_context);
            StartThreadStakeMiner(wallet_context, chainman, connman);
            LogPrint(BCLog::POS, "Wallets changed, restarted staking thread (%u wallets)\n", staked_wallets.size());
        }
        UninterruptibleSleep(std::chrono::milliseconds{250});
    }

    return (void*)0;
}
