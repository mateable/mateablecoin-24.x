#!/usr/bin/env python3
# Copyright (c) 2021 The Bitcoin Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test compact blocks HB selection logic."""

from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import assert_equal

# MateableCoin selects up to 8 high-bandwidth compact block peers (BIP152 and
# Bitcoin: 3). The test uses HB_LIMIT inbound intermediaries plus one outbound
# one, so the limit is reached as in Bitcoin's version with 3.
HB_LIMIT = 8
FIRST_INBOUND = 3
LAST_NODE = FIRST_INBOUND + HB_LIMIT - 1


class CompactBlocksConnectionTest(BitcoinTestFramework):
    """Test class for verifying selection of HB peer connections."""

    def set_test_params(self):
        self.setup_clean_chain = True
        self.num_nodes = LAST_NODE + 1

    def peer_info(self, from_node, to_node):
        """Query from_node for its getpeerinfo about to_node."""
        for peerinfo in self.nodes[from_node].getpeerinfo():
            if "(testnode%i)" % to_node in peerinfo['subver']:
                return peerinfo
        return None

    def setup_network(self):
        self.setup_nodes()
        # Start network with everyone disconnected
        self.sync_all()

    def relay_block_through(self, peer):
        """Relay a new block through peer peer, and return HB status between 1 and [2, FIRST_INBOUND..LAST_NODE]."""
        self.connect_nodes(peer, 0)
        self.generate(self.nodes[0], 1)
        self.disconnect_nodes(peer, 0)
        status_to = [self.peer_info(1, i)['bip152_hb_to'] for i in range(2, self.num_nodes)]
        status_from = [self.peer_info(i, 1)['bip152_hb_from'] for i in range(2, self.num_nodes)]
        assert_equal(status_to, status_from)
        return status_to

    def run_test(self):
        self.log.info("Testing reserved high-bandwidth mode slot for outbound peer...")

        # Connect everyone to node 0, and mine some blocks to get all nodes out of IBD.
        for i in range(1, self.num_nodes):
            self.connect_nodes(i, 0)
        self.generate(self.nodes[0], 2)
        for i in range(1, self.num_nodes):
            self.disconnect_nodes(i, 0)

        # Construct network topology:
        # - Node 0 is the block producer
        # - Node 1 is the "target" node being tested
        # - Nodes 2-5 are intermediaries.
        #   - Node 1 has an outbound connection to node 2
        #   - Node 1 has inbound connections from nodes FIRST_INBOUND..LAST_NODE
        inbounds = range(FIRST_INBOUND, LAST_NODE + 1)
        for i in inbounds:
            self.connect_nodes(i, 1)
        self.connect_nodes(1, 2)

        # Mine blocks subsequently relaying through the inbound nodes
        for nodeid in inbounds:
            status = self.relay_block_through(nodeid)
            assert_equal(status, [False] + [nodeid >= i for i in inbounds])

        # And again through each. This should not change HB status.
        for nodeid in inbounds:
            status = self.relay_block_through(nodeid)
            assert_equal(status, [False] + [True] * HB_LIMIT)

        # Now relay one block through peer 2 (outbound from node 1), so it should take HB status
        # from one of the inbounds.
        status = self.relay_block_through(2)
        assert_equal(status[0], True)
        assert_equal(sum(status), HB_LIMIT)

        # Now relay again through the inbounds. Since 2 is outbound, it should remain HB.
        for nodeid in inbounds:
            status = self.relay_block_through(nodeid)
            assert status[0]
            assert status[nodeid - 2]
            assert_equal(sum(status), HB_LIMIT)

        # Reconnect peer 2, and retry. Now all the inbounds should be HB again.
        self.disconnect_nodes(1, 2)
        self.connect_nodes(1, 2)
        for nodeid in inbounds:
            status = self.relay_block_through(nodeid)
            assert not status[0]
            assert status[nodeid - 2]
        assert_equal(status, [False] + [True] * HB_LIMIT)


if __name__ == '__main__':
    CompactBlocksConnectionTest().main()
