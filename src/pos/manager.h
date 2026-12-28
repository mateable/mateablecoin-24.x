// Copyright (c) 2023 The Mateable Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef POS_STAKEMAN_H
#define POS_STAKEMAN_H

#include <atomic>
#include <logging.h>
#include <pos/minter.h>
#include <shutdown.h>
#include <util/time.h>

namespace wallet {
struct WalletContext;
class CWallet;
} // namespace wallet

extern std::atomic<bool> fStakerRunning;
//! False when the node was started with -staking=0 (staking not allowed at all).
bool StakingAllowed();
//! Wallet window: the user asked for staking, allow it even if started with -staking=0.
void stakeman_allow_from_gui();
void stakeman_request_start();
void stakeman_request_stop();
void* stakeman_handler(wallet::WalletContext& wallet_context, ChainstateManager& chainman, CConnman* connman);

#endif // POS_STAKEMAN_H
