// SPDX-License-Identifier: GPL-3.0-only

//go:build tailnet

package main

import (
	"net"
	"net/http/httptest"
	"os"
	"strings"
	"testing"
	"time"

	"encoding/json"

	"github.com/tailscale/wireguard-go/tun"
	"tailscale.com/tstest/integration"
	"tailscale.com/tstest/integration/testcontrol"
	"tailscale.com/types/logger"
)

// The program and Tailscale's library against Tailscale's own test server,
// with no interface of the system's (a computer's test needs no root).

type whole struct {
	t    *testing.T
	c    *testcontrol.Server
	conn net.Conn
	in   *json.Decoder
	over chan bool
}

func control(t *testing.T, key string) *testcontrol.Server {
	c := &testcontrol.Server{DERPMap: integration.RunDERPAndSTUN(t, logger.Discard, "127.0.0.1"),
		RequireAuth: key == "", RequireAuthKey: key, AllNodesSameUser: true, MagicDNSDomain: "t.net", Logf: logger.Discard}
	c.HTTPTestServer = httptest.NewUnstartedServer(c)
	c.HTTPTestServer.Start()
	t.Cleanup(c.HTTPTestServer.Close)
	return c
}

func begin(t *testing.T, c *testcontrol.Server, dir, name string) *whole {
	here, there := net.Pipe()
	news := make(chan struct{}, 1)
	w := &whole{t: t, c: c, conn: here, in: json.NewDecoder(here), over: make(chan bool)}
	tn := &tunnel{dir: dir, name: name, news: news, open: func() (tun.Device, error) { return nil, nil }}
	go func() { run(there, dir, tn, news); close(w.over) }()
	t.Cleanup(func() { here.Close(); w.end() })
	return w
}

func (w *whole) end() {
	select {
	case <-w.over:
	case <-time.After(15 * time.Second):
		w.t.Error("it does not end")
	}
}

func (w *whole) say(s string) { _, _ = w.conn.Write([]byte(s + "\n")) }

func (w *whole) until(what string, ok func(status) bool) status {
	w.t.Helper()
	var last status
	_ = w.conn.SetReadDeadline(time.Now().Add(30 * time.Second))
	for {
		var s status
		if err := w.in.Decode(&s); err != nil {
			w.t.Fatalf("%s: %v, last %+v", what, err, last)
		}
		if last = s; ok(s) {
			return s
		}
	}
}

func is(st state) func(status) bool { return func(s status) bool { return s.State == st } }

// expiry is when the sign-in of the devices named pixel-2 runs out
func expiry(c *testcontrol.Server, at time.Time) {
	for _, n := range c.AllNodes() {
		if strings.HasPrefix(n.Name, "pixel-2.") {
			n.KeyExpiry = at
			c.UpdateNode(n)
		}
	}
}

func (w *whole) phone() {
	w.t.Helper()
	w.say(`{"do":"link","server":"` + w.c.BaseURL() + `"}`)
	s := w.until("a link", is(link))
	// a new sign-in is a new time, which this server copies from the last
	expiry(w.c, time.Time{})
	if !strings.HasPrefix(s.Link, w.c.BaseURL()+"/auth/") || !w.c.CompleteAuth(s.Link) {
		w.t.Fatal(s.Link)
	}
}

func TestLinkRestartEndAndSignOut(t *testing.T) {
	t.Parallel()
	c := control(t, "")
	other := begin(t, c, t.TempDir(), "den-pc")
	other.phone()
	other.until("the other one up", is(up))

	dir := t.TempDir()
	w := begin(t, c, dir, "pixel-2")
	w.phone()
	s := w.until("up, with the other device", func(s status) bool { return s.State == up && len(s.Devices) == 1 })
	if s.Me.Name != "pixel-2" || !strings.HasPrefix(s.Me.Addr, "100.") || s.Devices[0].Name != "den-pc" {
		t.Fatalf("%+v", s)
	}
	w.conn.Close()
	w.end()

	w = begin(t, c, dir, "pixel-2")
	if again := w.until("up by itself", is(up)); again.Me != s.Me {
		t.Fatalf("%+v, was %+v", again.Me, s.Me)
	}
	expiry(c, time.Now().Add(-time.Minute))
	w.until("ended", is(ended))
	w.phone()
	w.until("up again", is(up))
	w.say(`{"do":"signout"}`)
	w.until("signed out", is(needToken))
	w.end()
	if files, _ := os.ReadDir(dir); len(files) != 0 {
		t.Fatal(files)
	}
}

func TestAKeyRefusedAndOneTaken(t *testing.T) {
	t.Parallel()
	c := control(t, "tskey-auth-good")
	w := begin(t, c, t.TempDir(), "pixel-2")
	w.say(`{"do":"token","token":"tskey-auth-bad","server":"` + c.BaseURL() + `"}`)
	w.until("refused", func(s status) bool { return s.State == needToken && s.Why == whyToken })
	w.say(`{"do":"token","token":"tskey-auth-good","server":"` + c.BaseURL() + `"}`)
	w.until("up", is(up))
}

func TestNoAnswer(t *testing.T) {
	t.Parallel()
	w := begin(t, nil, t.TempDir(), "pixel-2")
	w.say(`{"do":"link","server":"http://127.0.0.1:9"}`)
	w.until("offline", func(s status) bool { return s.State == joining && s.Why == whyOffline })
}
