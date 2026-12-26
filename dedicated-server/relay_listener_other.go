// SPDX-License-Identifier: GPL-3.0-only
//go:build !windows

package main

import "net"

func listenRelayUDP(addr *net.UDPAddr) (*net.UDPConn, error) {
	return net.ListenUDP("udp4", addr)
}
