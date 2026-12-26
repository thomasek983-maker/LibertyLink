// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"net"
	"testing"
)

func TestRelayDiscoveryPortCannotShareSpecificAddress(t *testing.T) {
	specific, err := net.ListenUDP("udp4", &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1)})
	if err != nil {
		t.Fatal(err)
	}
	defer specific.Close()
	port := specific.LocalAddr().(*net.UDPAddr).Port
	other, err := listenRelayUDP(&net.UDPAddr{IP: net.IPv4zero, Port: port})
	if err == nil {
		other.Close()
		t.Fatal("relay discovery wildcard shared occupied specific-address port")
	}
	if err := specific.Close(); err != nil {
		t.Fatal(err)
	}
	relay, err := listenRelayUDP(&net.UDPAddr{IP: net.IPv4zero, Port: port})
	if err != nil {
		t.Fatal(err)
	}
	defer relay.Close()
	other, err = net.ListenUDP("udp4", &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: port})
	if err == nil {
		other.Close()
		t.Fatal("another listener shared the discovery relay wildcard port")
	}
}
