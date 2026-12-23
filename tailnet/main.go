// SPDX-License-Identifier: GPL-3.0-only

//go:build tailnet

// zyper-tailscale: Private Network's program for Tailscale (README.md).
package main

import (
	"flag"
	"net"
	"os"
)

func main() {
	socket := flag.String("socket", "", "where ZyperOS listens")
	dir := flag.String("dir", "", "the service's folder on the card")
	name := flag.String("name", "", "this handheld's name")
	flag.Parse()

	conn, err := net.Dial("unix", *socket)
	if err != nil || *dir == "" {
		os.Exit(1)
	}
	news := make(chan struct{}, 1)
	run(conn, *dir, &tunnel{dir: *dir, name: *name, news: news, open: openTun}, news)
}
