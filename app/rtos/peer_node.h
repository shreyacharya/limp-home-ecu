/**
 * @file peer_node.h
 * @brief On-board peer on FDCAN2 (connector J8): wire J7 to J8 to test the ECU without a PC.
 */
#ifndef PEER_NODE_H
#define PEER_NODE_H

/** Start FDCAN2 and the peer task. Call after FDCAN1 is running. */
void peer_node_start(void);

#endif /* PEER_NODE_H */
