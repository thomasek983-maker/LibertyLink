// SPDX-License-Identifier: GPL-3.0-only
//go:build windows

package main

import (
	"context"
	"fmt"
	"net"
	"syscall"
)

// Winsock SO_EXCLUSIVEADDRUSE is the complement of SO_REUSEADDR (Winsock2.h).
// Set it before bind; otherwise a Windows wildcard discovery socket can share
// a port with an existing specific-address listener and receive ambiguous data.
// https://learn.microsoft.com/en-us/windows/win32/winsock/so-exclusiveaddruse
const soExclusiveAddrUse = ^syscall.SO_REUSEADDR

func listenRelayUDP(addr *net.UDPAddr) (*net.UDPConn, error) {
	config := net.ListenConfig{Control: func(_, _ string, raw syscall.RawConn) error {
		var optionErr error
		if err := raw.Control(func(fd uintptr) {
			optionErr = syscall.SetsockoptInt(syscall.Handle(fd), syscall.SOL_SOCKET, soExclusiveAddrUse, 1)
		}); err != nil {
			return err
		}
		if optionErr != nil {
			return fmt.Errorf("exclusive UDP bind: %w", optionErr)
		}
		return nil
	}}
	packet, err := config.ListenPacket(context.Background(), "udp4", addr.String())
	if err != nil {
		return nil, err
	}
	conn, ok := packet.(*net.UDPConn)
	if !ok {
		packet.Close()
		return nil, fmt.Errorf("unexpected UDP socket type")
	}
	return conn, nil
}
