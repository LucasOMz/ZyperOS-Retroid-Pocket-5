// SPDX-License-Identifier: GPL-3.0-only

//go:build tailnet

package main

import (
	"context"
	"net/netip"
	"os/exec"
	"sort"
	"strings"
	"sync"
	"time"

	"github.com/tailscale/wireguard-go/tun"
	"tailscale.com/client/local"
	"tailscale.com/ipn"
	"tailscale.com/ipn/ipnstate"
	"tailscale.com/tsnet"
)

const (
	ifName = "mesh0"
	// Tailscale's own, for what any way between two devices carries
	mtu = 1280
	// Every address of the network is in 100.64.0.0/10
	prefix = "/10"
	answer = 2 * time.Second
)

// tunnel is Tailscale's library on a network interface of ours. It carries
// the player's devices only: the default route, the name server and the
// firewall stay as they are, which is why no router of the library's is in
// the build.
type tunnel struct {
	dir, name string
	news      chan<- struct{}
	open      func() (tun.Device, error)

	srv    *tsnet.Server
	lc     *local.Client
	cancel context.CancelFunc
	addr   netip.Addr

	mu      sync.Mutex
	link    string
	refused bool
}

func openTun() (tun.Device, error) { return tun.CreateTUN(ifName, mtu) }

func ip(args ...string) bool { return exec.Command("ip", args...).Run() == nil }

func (t *tunnel) Start(server, key string) error {
	t.Close()
	t.mu.Lock()
	t.link, t.refused = "", false
	t.mu.Unlock()
	dev, err := t.open()
	if err != nil {
		return err
	}
	quiet := func(string, ...any) {} // its lines have names and addresses
	srv := &tsnet.Server{Dir: t.dir, Hostname: t.name, Tun: dev, ControlURL: server, AuthKey: key, Logf: quiet, UserLogf: quiet}
	if err := srv.Start(); err != nil {
		if dev != nil {
			_ = dev.Close()
		}
		return err
	}
	lc, err := srv.LocalClient()
	if err != nil {
		_ = srv.Close()
		return err
	}
	ctx, cancel := context.WithCancel(context.Background())
	t.srv, t.lc, t.cancel = srv, lc, cancel
	go t.listen(ctx, lc, key != "")
	return nil
}

func (t *tunnel) listen(ctx context.Context, lc *local.Client, key bool) {
	joined := false
	// The library closes a watch that fell behind
	for ctx.Err() == nil {
		t.watch(ctx, lc, key, &joined)
		select {
		case <-ctx.Done():
		case <-time.After(time.Second):
		}
	}
}

func (t *tunnel) watch(ctx context.Context, lc *local.Client, key bool, joined *bool) {
	w, err := lc.WatchIPNBus(ctx, ipn.NotifyInitialState|ipn.NotifyPeerChanges|ipn.NotifyNoNetMap)
	if err != nil {
		return
	}
	defer w.Close()
	for {
		n, err := w.Next()
		if err != nil {
			return
		}
		if n.LoginFinished != nil || n.State != nil && *n.State == ipn.Running {
			*joined = true
		}
		t.mu.Lock()
		if n.BrowseToURL != nil {
			t.link = *n.BrowseToURL
		}
		if n.ErrMessage != nil && key && refusal(*n.ErrMessage, *joined) {
			t.refused = true
		}
		t.mu.Unlock()
		select {
		case t.news <- struct{}{}:
		default:
		}
	}
}

func (t *tunnel) Look() look {
	ctx, cancel := context.WithTimeout(context.Background(), answer)
	defer cancel()
	t.mu.Lock()
	l := look{Link: t.link, Refused: t.refused}
	t.mu.Unlock()
	st, err := t.lc.Status(ctx)
	if err != nil {
		return l
	}
	l.State = st.BackendState
	if st.Self != nil {
		l.Me = me{Name: name(st.Self), Addr: address(st.Self)}
	}
	for _, p := range st.Peer {
		if p.ShareeNode || address(p) == "" {
			continue
		}
		d := device{Name: name(p), Addr: address(p), OS: strings.ToLower(p.OS), Online: p.Online}
		if !p.Online && !p.LastSeen.IsZero() {
			d.Seen = p.LastSeen.Unix()
		}
		l.Devices = append(l.Devices, d)
	}
	sort.Slice(l.Devices, func(i, j int) bool {
		a, b := l.Devices[i], l.Devices[j]
		return a.Name < b.Name || a.Name == b.Name && a.Addr < b.Addr
	})
	if l.State == "Running" && !t.carry(l.Me.Addr) {
		l.State = "NoState"
	}
	return l
}

// carry gives the interface this device's address, once
func (t *tunnel) carry(addr string) bool {
	a, err := netip.ParseAddr(addr)
	if err != nil {
		return false
	}
	if a == t.addr || t.srv.Tun == nil {
		return true
	}
	if t.addr.IsValid() {
		ip("addr", "flush", "dev", ifName)
	}
	if !ip("addr", "add", addr+prefix, "dev", ifName) || !ip("link", "set", ifName, "up") {
		return false
	}
	t.addr = a
	return true
}

func (t *tunnel) Login() {
	ctx, cancel := context.WithTimeout(context.Background(), answer)
	defer cancel()
	_ = t.lc.StartLoginInteractive(ctx)
}

func (t *tunnel) Logout() {
	ctx, cancel := context.WithTimeout(context.Background(), 2*answer)
	defer cancel()
	_ = t.lc.Logout(ctx)
}

func (t *tunnel) Close() {
	if t.srv == nil {
		return
	}
	t.cancel()
	_ = t.srv.Close()
	t.srv, t.lc, t.addr = nil, nil, netip.Addr{}
}

func address(p *ipnstate.PeerStatus) string {
	for _, a := range p.TailscaleIPs {
		if a.Is4() {
			return a.String()
		}
	}
	return ""
}

// name is the device's on the network, the first part of its DNS name, which
// the player can change, or what it calls itself
func name(p *ipnstate.PeerStatus) string {
	if n, _, _ := strings.Cut(p.DNSName, "."); n != "" {
		return n
	}
	return p.HostName
}
