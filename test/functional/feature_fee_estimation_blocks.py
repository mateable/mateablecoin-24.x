#!/usr/bin/env python3
# Copyright (c) 2027 The MateableCoin developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""MateableCoin fee estimation from recent blocks (node/blockfees.h).

A node that has only just started has not watched any transactions confirm,
so Bitcoin Core's estimator has no data and wallets fall back to -fallbackfee.
MateableCoin also estimates from the blocks on disk: while recent blocks have
plenty of room, the minimum relay fee is the estimate, available right away.
"""
from decimal import Decimal

from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import assert_equal

MIN_RELAY = Decimal("0.00001000")


class BlockFeeEstimationTest(BitcoinTestFramework):
    def set_test_params(self):
        self.num_nodes = 2

    def skip_test_if_missing_module(self):
        self.skip_if_no_wallet()

    def check_estimates(self, node):
        for target in (1, 2, 6, 24, 144, 1008):
            for mode in ("conservative", "economical"):
                res = node.estimatesmartfee(target, mode)
                assert "errors" not in res, res
                assert_equal(res["feerate"], MIN_RELAY)
                assert_equal(res["blocks"], max(target, 2))

    def run_test(self):
        node = self.nodes[0]
        self.log.info("A freshly started node gives an estimate right away (quiet chain: the minimum fee)")
        assert_equal(node.getmempoolinfo()["size"], 0)
        self.check_estimates(node)

        self.log.info("The wallet uses it instead of the fallback fee")
        addr = self.nodes[1].getnewaddress()
        res = node.sendtoaddress(address=addr, amount=1, conf_target=6, verbose=True)
        assert_equal(res["fee_reason"], "Recent blocks")
        tx = node.gettransaction(res["txid"])
        vsize = node.getmempoolentry(res["txid"])["vsize"]
        # the wallet sizes signatures at their maximum, so allow a couple of bytes
        assert MIN_RELAY * vsize / 1000 <= -tx["fee"] <= MIN_RELAY * (vsize + 3) / 1000, (tx["fee"], vsize)

        self.log.info("Without a confirmation target the wallet still uses -paytxfee as before")
        res = node.sendtoaddress(address=addr, amount=1, verbose=True)
        assert_equal(res["fee_reason"], "PayTxFee set")

        self.log.info("fundrawtransaction with a target uses the same estimate")
        raw = node.createrawtransaction([], {addr: 1})
        funded = node.fundrawtransaction(raw, {"conf_target": 6})
        decoded = node.decoderawtransaction(funded["hex"])
        # unsigned, so the wallet adds the signature size it expects: about 110 vbytes per input
        assert MIN_RELAY * decoded["vsize"] / 1000 < funded["fee"] <= MIN_RELAY * (decoded["vsize"] + 120 * len(decoded["vin"])) / 1000, funded

        self.log.info("Estimates stay available after more blocks and after a restart")
        self.generate(node, 10)
        self.check_estimates(node)
        self.restart_node(0)
        self.check_estimates(self.nodes[0])


if __name__ == '__main__':
    BlockFeeEstimationTest().main()
