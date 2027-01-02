#!/usr/bin/env python3
# Copyright (c) 2027 The MateableCoin developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""MateableCoin wallet staking.

- per-wallet staking on/off (setwalletstaking) and the staking reserve
- staking-only unlock: an encrypted wallet unlocked for staking can stake
  but cannot sign or send anything
- only wallets with staking turned on produce proof-of-stake blocks
- settings survive a restart; lock/unlock transitions
- staking keeps working when wallets are loaded/unloaded while it runs
- -staking=0 refuses setstaking
"""
import time
from decimal import Decimal

from test_framework.blocktools import burn_premine
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import (
    assert_equal,
    assert_greater_than,
    assert_raises_rpc_error,
)

PASS = "test-passphrase-123"
STAKE_ARGS = ["-fallbackfee=0.001", "-stakethreadignorepeers=1", "-stakethreadconddelayms=2000", "-debug=pos"]


class WalletStakingTest(BitcoinTestFramework):
    def set_test_params(self):
        self.num_nodes = 1
        self.setup_clean_chain = True
        self.extra_args = [STAKE_ARGS]

    def skip_test_if_missing_module(self):
        self.skip_if_no_wallet()

    # ---- helpers
    def tick(self, sec):
        self.mocktime += sec
        self.nodes[0].setmocktime(self.mocktime)

    def wallet_of(self, txid):
        for name in ("stk", "other"):
            if name not in self.nodes[0].listwallets():
                continue
            try:
                self.nodes[0].get_wallet_rpc(name).gettransaction(txid)
                return name
            except Exception as e:
                self.log.debug(f"{name} gettransaction {txid}: {e}")
        return None

    def pos_blocks_since(self, h0):
        node = self.nodes[0]
        out = []
        for h in range(h0 + 1, node.getblockcount() + 1):
            b = node.getblock(node.getblockhash(h), 2)
            if b.get("pow_algo") == "pos" or "proof-of-stake" in (b.get("flags") or ""):
                out.append((h, b["tx"][1]["txid"]))
        return out

    def wait_for_stakes(self, h0, n, rounds=90):
        for _ in range(rounds):
            self.tick(60)
            time.sleep(1.5)
            got = self.pos_blocks_since(h0)
            if len(got) >= n:
                return got
        return self.pos_blocks_since(h0)

    def assert_staking_only_refused(self, fn, *args):
        assert_raises_rpc_error(None, "staking only", fn, *args)

    def run_test(self):
        node = self.nodes[0]
        self.mocktime = int(time.time())
        node.setmocktime(self.mocktime)
        burn_premine(self, node)

        self.log.info("Setup: two funded wallets with aged coins")
        node.createwallet(wallet_name="stk", descriptors=True)
        node.createwallet(wallet_name="other", descriptors=True)
        stk = node.get_wallet_rpc("stk")
        other = node.get_wallet_rpc("other")
        a_stk, a_oth = stk.getnewaddress(), other.getnewaddress()
        for i in range(70):
            self.tick(180)
            self.generatetoaddress(node, 1, a_stk if i % 2 == 0 else a_oth, sync_fun=self.no_op)
        assert_greater_than(stk.getbalance(), 0)
        assert_greater_than(other.getbalance(), 0)

        self.log.info("Per-wallet staking and the staking reserve")
        assert_equal(other.getwalletinfo()["staking_enabled"], False)
        assert_equal(stk.getwalletinfo()["staking_enabled"], False)
        assert_equal(stk.setwalletstaking(True), {"walletname": "stk", "staking_enabled": True})
        other.setwalletstaking(True)
        assert_equal(other.setwalletstaking(False), {"walletname": "other", "staking_enabled": False})
        assert_equal(other.getwalletinfo()["staking_enabled"], False)
        assert_equal(stk.getwalletinfo()["staking_enabled"], True)
        r = other.setstakingreserve(1234.5)
        assert_equal(float(r["staking_reserve"]), 1234.5)
        assert_equal(float(other.getwalletinfo()["staking_reserve"]), 1234.5)
        assert_raises_rpc_error(None, None, other.setstakingreserve, -1)

        self.log.info("Staking-only unlock")
        stk.encryptwallet(PASS)
        inf = stk.getwalletinfo()
        assert_equal((inf["unlocked_until"], inf["unlocked_for_staking_only"]), (0, False))
        stk.walletpassphrase(PASS, 0, True)
        inf = stk.getwalletinfo()
        assert_equal((inf["unlocked_until"], inf["unlocked_for_staking_only"]), (0, True))
        time.sleep(3)
        assert_equal(stk.getwalletinfo()["unlocked_for_staking_only"], True)

        self.log.info("A staking-only wallet can't sign or send anything")
        dest = other.getnewaddress()
        mem0 = len(node.getrawmempool())
        self.assert_staking_only_refused(stk.sendtoaddress, dest, 1)
        self.assert_staking_only_refused(stk.sendmany, "", {dest: 1})
        for fn, arg in ((stk.send, {dest: 1}), (stk.sendall, [dest])):
            try:
                res = fn(arg)
                assert_equal(res.get("complete"), False)
            except Exception:
                pass  # refused outright is fine too
        utxo = stk.listunspent()[0]
        raw = node.createrawtransaction([{"txid": utxo["txid"], "vout": utxo["vout"]}], {dest: utxo["amount"] - Decimal("0.01")})
        self.assert_staking_only_refused(stk.signrawtransactionwithwallet, raw)
        psbt = stk.walletcreatefundedpsbt([], {dest: 1})["psbt"]
        self.assert_staking_only_refused(stk.walletprocesspsbt, psbt)
        assert_equal(stk.walletprocesspsbt(psbt, False)["complete"], False)
        legacy_addr = stk.getnewaddress("", "legacy")
        assert_raises_rpc_error(None, None, stk.signmessage, legacy_addr, "hello")
        self.assert_staking_only_refused(stk.listdescriptors, True)
        self.assert_staking_only_refused(stk.bumpfee, "0" * 64)
        assert_equal(len(node.getrawmempool()), mem0)
        assert_greater_than(stk.getbalance(), 0)

        self.log.info("Only the wallet with staking on produces PoS blocks, while staking-only")
        h0 = node.getblockcount()
        node.setstaking(True)
        got = self.wait_for_stakes(h0, n=3)
        owners = [self.wallet_of(t) for _, t in got]
        assert len(got) >= 3, owners
        assert all(o == "stk" for o in owners), owners

        self.log.info("Settings survive a restart")
        node.setstaking(False)
        self.restart_node(0, extra_args=STAKE_ARGS + [f"-mocktime={self.mocktime}"])  # blocks are "in the future" otherwise
        node = self.nodes[0]
        node.setmocktime(self.mocktime)
        node.loadwallet("stk")
        node.loadwallet("other")
        stk = node.get_wallet_rpc("stk")
        other = node.get_wallet_rpc("other")
        assert_equal(other.getwalletinfo()["staking_enabled"], False)
        assert_equal(float(other.getwalletinfo()["staking_reserve"]), 1234.5)
        assert_equal(stk.getwalletinfo()["unlocked_for_staking_only"], False)

        self.log.info("Lock and unlock transitions")
        stk.walletpassphrase(PASS, 0, True)
        stk.walletlock()
        inf = stk.getwalletinfo()
        assert_equal((inf["unlocked_until"], inf["unlocked_for_staking_only"]), (0, False))
        stk.walletpassphrase(PASS, 0, True)
        stk.walletpassphrase(PASS, 120)
        inf = stk.getwalletinfo()
        assert_equal(inf["unlocked_for_staking_only"], False)
        assert_greater_than(inf["unlocked_until"], 0)
        assert_equal(len(stk.sendtoaddress(dest, 1)), 64)
        stk.walletpassphrase(PASS, 0, True)
        stk.walletpassphrase(PASS, 2)  # full unlock for 2 s, e.g. to send
        time.sleep(5)
        assert_equal(stk.getwalletinfo()["unlocked_for_staking_only"], True)  # back to staking-only, keeps staking
        self.assert_staking_only_refused(stk.sendtoaddress, dest, 1)
        stk.walletpassphrase(PASS, 120)
        stk.walletlock()
        inf = stk.getwalletinfo()
        assert_equal((inf["unlocked_until"], inf["unlocked_for_staking_only"]), (0, False))
        stk.walletpassphrase(PASS, 0, True)
        assert_equal(stk.getwalletinfo()["unlocked_for_staking_only"], True)
        assert_raises_rpc_error(None, None, stk.walletpassphrase, "wrong-pass", 0, False)
        assert_equal(stk.getwalletinfo()["unlocked_for_staking_only"], True)

        self.log.info("Staking keeps working as wallets are loaded and unloaded")
        assert_equal(other.setwalletstaking(True)["staking_enabled"], True)
        stk.walletlock()  # stk can't stake now, so new stakes must come from other
        node.setstaking(True)
        node.setstaking(False)
        node.setstaking(True)  # a quick off/on used to leave the staker dead
        time.sleep(2)
        assert_equal(node.getstakinginfo()["enabled"], True)
        t0 = time.time()
        node.unloadwallet("other")
        assert time.time() - t0 < 20, "unloadwallet hung while staking"
        h1 = node.getblockcount()
        node.loadwallet("other")  # loaded after staking started
        other = node.get_wallet_rpc("other")
        got = self.wait_for_stakes(h1, n=2)
        owners = [self.wallet_of(t) for _, t in got]
        assert got and all(o == "other" for o in owners), owners
        node.createwallet(wallet_name="late", descriptors=True)
        assert_equal(node.get_wallet_rpc("late").getwalletinfo()["staking_enabled"], False)
        node.setstaking(False)
        other.setwalletstaking(False)

        self.log.info("-staking=0 refuses setstaking")
        self.restart_node(0, extra_args=STAKE_ARGS + ["-staking=0", f"-mocktime={self.mocktime}"])
        assert_raises_rpc_error(None, "-staking=0", self.nodes[0].setstaking, True)
        time.sleep(1)
        assert_equal(self.nodes[0].getstakinginfo()["enabled"], False)


if __name__ == '__main__':
    WalletStakingTest().main()
