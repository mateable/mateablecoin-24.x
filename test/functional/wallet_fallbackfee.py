#!/usr/bin/env python3
# Copyright (c) 2017-2021 The Bitcoin Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test wallet replace-by-fee capabilities in conjunction with the fallbackfee."""

from test_framework.blocktools import COINBASE_MATURITY
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import assert_equal

class WalletRBFTest(BitcoinTestFramework):
    def set_test_params(self):
        self.num_nodes = 1
        self.setup_clean_chain = True

    def skip_test_if_missing_module(self):
        self.skip_if_no_wallet()

    def run_test(self):
        self.generate(self.nodes[0], COINBASE_MATURITY + 1)

        # sending a transaction without fee estimations must be possible by default on regtest
        self.nodes[0].sendtoaddress(self.nodes[0].getnewaddress(), 1)

        # MateableCoin: Bitcoin checks that sending fails with -fallbackfee=0 when fee
        # estimation has no data. MateableCoin wallets pay -paytxfee (at least the
        # relay fee, can't be 0) unless a confirmation target is asked for, and then
        # the estimate from recent blocks always has an answer, so sending with a
        # confirmation target must still work without a fallback fee.
        self.restart_node(0, extra_args=["-fallbackfee=0"])
        node = self.nodes[0]
        txid = node.sendtoaddress(address=node.getnewaddress(), amount=1, conf_target=6)
        assert node.gettransaction(txid)["fee"] < 0
        funded = node.fundrawtransaction(node.createrawtransaction([], {node.getnewaddress(): 1}), {"conf_target": 6})
        assert funded["fee"] > 0
        node.sendmany(dummy="", amounts={node.getnewaddress(): 1}, conf_target=6)
        assert_equal(node.estimatesmartfee(6)["feerate"], node.getnetworkinfo()["relayfee"])

if __name__ == '__main__':
    WalletRBFTest().main()
