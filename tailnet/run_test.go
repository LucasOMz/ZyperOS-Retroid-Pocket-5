// SPDX-License-Identifier: GPL-3.0-only

package main

import (
	"errors"
	"net"
	"os"
	"path/filepath"
	"strings"
	"testing"
	"time"
)

type fake struct {
	l                       look
	starts                  []string
	broken                  bool
	logouts, closes, logins int
}

func (f *fake) Start(server, key string) error {
	f.starts = append(f.starts, server+"|"+key)
	if f.broken {
		return errors.New("no tun")
	}
	return nil
}
func (f *fake) Look() look { return f.l }
func (f *fake) Login()     { f.logins++ }
func (f *fake) Logout()    { f.logouts++ }
func (f *fake) Close()     { f.closes++ }

var t0 = time.Unix(1_797_990_000, 0)

func at(s int) time.Time { return t0.Add(time.Duration(s) * time.Second) }

func want(t *testing.T, s *session, sec int, st state, w why) status {
	t.Helper()
	got := s.status(at(sec))
	if got.State != st || got.Why != w {
		t.Fatalf("at %d s: %q %q, wanted %q %q", sec, got.State, got.Why, st, w)
	}
	return got
}

func TestNeverSignedInStartsNothing(t *testing.T) {
	f := &fake{}
	s := newSession(f, t.TempDir())
	s.begin(at(0))
	s.do(command(`{"do":"refresh"}`), at(1))
	want(t, s, 1, needToken, "")
	if len(f.starts) != 0 {
		t.Fatal("the library was started")
	}
}

func TestASignInByLink(t *testing.T) {
	f := &fake{}
	dir := t.TempDir()
	s := newSession(f, dir)
	s.do(command(`{"do":"link"}`), at(0))
	f.l = look{State: "NeedsLogin"}
	want(t, s, 1, joining, "")
	want(t, s, 21, joining, whyOffline)
	f.l.Link = "https://login.tailscale.com/a/1a2b"
	if got := want(t, s, 22, link, ""); got.Link != f.l.Link {
		t.Fatal(got.Link)
	}
	if _, err := os.Stat(filepath.Join(dir, signedFile)); err == nil {
		t.Fatal("signed in before a phone was")
	}
	f.l = look{State: "NeedsMachineAuth"}
	want(t, s, 23, joining, whyApprove)
	f.l = look{State: "Running", Me: me{"pixel-2", "100.64.0.2"}, Devices: []device{{Name: "den-pc"}}}
	if got := want(t, s, 24, up, ""); got.Me.Name != "pixel-2" || len(got.Devices) != 1 || got.Link != "" {
		t.Fatal(got)
	}
	if _, err := os.Stat(filepath.Join(dir, signedFile)); err != nil {
		t.Fatal(err)
	}
}

func signedIn(t *testing.T) (*fake, *session, string) {
	dir := t.TempDir()
	_ = os.WriteFile(filepath.Join(dir, signedFile), nil, 0o600)
	_ = os.WriteFile(filepath.Join(dir, "tailscaled.state"), []byte("{}"), 0o600)
	f := &fake{l: look{State: "Running"}}
	s := newSession(f, dir)
	s.begin(at(0))
	want(t, s, 0, up, "")
	return f, s, dir
}

func TestAnEndedSignInWaitsForThePlayer(t *testing.T) {
	f, s, _ := signedIn(t)
	f.l = look{State: "NeedsLogin", Link: "https://login.tailscale.com/a/old"}
	if got := want(t, s, 5, ended, ""); got.Link != "" {
		t.Fatal("a link nobody asked for")
	}
	s.do(command(`{"do":"link"}`), at(6))
	f.l.Link = ""
	want(t, s, 6, joining, "")
	want(t, s, 7, joining, "")
	if f.logins != 1 {
		t.Fatalf("a new link asked %d times", f.logins)
	}
	f.l.Link = "https://login.tailscale.com/a/new"
	want(t, s, 7, link, "")
	if len(f.starts) != 2 {
		t.Fatal(f.starts)
	}
	f.l = look{State: "Running"}
	want(t, s, 8, up, "")
	f.l = look{State: "NeedsLogin"}
	want(t, s, 9, ended, "")
}

func TestASignInStopped(t *testing.T) {
	f, s, dir := signedIn(t)
	f.l = look{State: "NeedsLogin"}
	want(t, s, 1, ended, "")
	s.do(command(`{"do":"link"}`), at(2))
	f.l.Link = "https://login.tailscale.com/a/new"
	want(t, s, 3, link, "")
	s.do(command(`{"do":"cancel"}`), at(4))
	want(t, s, 5, ended, "")
	if _, err := os.Stat(filepath.Join(dir, signedFile)); err != nil {
		t.Fatal("the sign-in before went with it")
	}
	// The phone goes on after all: nobody waits for it now
	if f.closes != 1 {
		t.Fatal("its link is still waited for")
	}
	f.l = look{State: "Running", Me: me{"pixel-2", "100.64.0.2"}}
	want(t, s, 6, ended, "")
	s.do(command(`{"do":"refresh"}`), at(7))
	want(t, s, 7, ended, "")
	// and the player signs in again
	f.l = look{State: "NeedsLogin", Link: "https://login.tailscale.com/a/newer"}
	s.do(command(`{"do":"link"}`), at(8))
	want(t, s, 9, link, "")
}

func TestStoppedTooLate(t *testing.T) {
	f, s, _ := signedIn(t)
	f.l = look{State: "NeedsLogin"}
	want(t, s, 1, ended, "")
	s.do(command(`{"do":"link"}`), at(2))
	f.l = look{State: "Running", Me: me{"pixel-2", "100.64.0.2"}}
	s.do(command(`{"do":"cancel"}`), at(3))
	want(t, s, 4, up, "")
}

func TestTheFirstSignInStopped(t *testing.T) {
	f := &fake{l: look{State: "NeedsLogin", Link: "https://login.tailscale.com/a/1"}}
	dir := t.TempDir()
	s := newSession(f, dir)
	s.do(command(`{"do":"link","server":"https://vpn.example.com"}`), at(0))
	want(t, s, 1, link, "")
	s.do(command(`{"do":"cancel"}`), at(2))
	f.l = look{State: "Running", Me: me{"pixel-2", "100.64.0.2"}}
	want(t, s, 3, needToken, "")
	if files, _ := os.ReadDir(dir); len(files) != 0 {
		t.Fatal("left on the card")
	}
}

func TestALostServerAfterBeingUp(t *testing.T) {
	f, s, _ := signedIn(t)
	want(t, s, 1000, up, "")
	f.l = look{State: "Starting"}
	want(t, s, 1001, joining, "")
	want(t, s, 1021, joining, whyOffline)
}

func TestAnAuthKey(t *testing.T) {
	f := &fake{}
	s := newSession(f, t.TempDir())
	s.do(command(`{"do":"token","token":"tskey-auth-k1"}`), at(0))
	if f.starts[0] != "|tskey-auth-k1" {
		t.Fatal(f.starts)
	}
	f.l = look{State: "NeedsLogin", Refused: true}
	want(t, s, 1, needToken, whyToken)
	f.l = look{State: "NeedsLogin", Link: "https://x/a"}
	want(t, s, 2, needToken, whyToken)
	s.do(command(`{"do":"token","token":"tskey-auth-k2"}`), at(3))
	f.l = look{State: "Running"}
	want(t, s, 4, up, "")
}

func TestTheirOwnServer(t *testing.T) {
	f, s, dir := signedIn(t)
	s.do(command(`{"do":"link","server":"https://vpn.example.com"}`), at(1))
	if _, err := os.Stat(filepath.Join(dir, "tailscaled.state")); err == nil {
		t.Fatal("the other server's key was kept")
	}
	if f.starts[1] != "https://vpn.example.com|" {
		t.Fatal(f.starts)
	}
	if got := want(t, s, 2, up, ""); got.Server != "https://vpn.example.com" {
		t.Fatal(got.Server)
	}
	again := newSession(f, dir)
	again.begin(at(3))
	if f.starts[2] != "https://vpn.example.com|" {
		t.Fatal(f.starts)
	}
	s.do(command(`{"do":"link","server":"https://vpn.example.com"}`), at(4))
	if _, err := os.Stat(filepath.Join(dir, signedFile)); err != nil {
		t.Fatal("the same server is no new one")
	}
}

func TestNoInterface(t *testing.T) {
	f := &fake{broken: true}
	s := newSession(f, t.TempDir())
	s.do(command(`{"do":"link"}`), at(0))
	want(t, s, 1, failed, whyTunnel)
	f.broken = false
	s.do(command(`{"do":"refresh"}`), at(2))
	want(t, s, 3, joining, "")
}

func TestSignOutLeavesNothing(t *testing.T) {
	f, s, dir := signedIn(t)
	s.do(command(`{"do":"signout"}`), at(1))
	files, _ := os.ReadDir(dir)
	if f.logouts != 1 || f.closes == 0 || !s.done || len(files) != 0 {
		t.Fatal(f.logouts, f.closes, s.done, files)
	}
	want(t, s, 2, needToken, "")
}

func TestLines(t *testing.T) {
	for _, bad := range []string{"", "{", `{"do":"dance"}`, `{"do":"token"}`, `{"do":"link","server":"ftp://x"}`,
		`{"do":"link","server":"https://"}`, `{"do":"link","server":"https://a:b@x"}`, `{"do":"` + strings.Repeat("a", 5000) + `"}`} {
		if c := command(bad); c.Do != "" {
			t.Errorf("%.40q is %+v", bad, c)
		}
	}
	got := status{State: link, Link: "https://x/a?b=1&c=2"}.line()
	if got != `{"state":"link","why":"","link":"https://x/a?b=1&c=2","self":{"name":"","addr":""},"devices":[]}` {
		t.Error(got)
	}
}

func TestTheLoop(t *testing.T) {
	here, there := net.Pipe()
	f, news, over := &fake{l: look{State: "Running"}}, make(chan struct{}), make(chan bool)
	go func() { run(there, t.TempDir(), f, news); close(over) }()
	say := func(s string) { _, _ = here.Write([]byte(s + "\n")) }
	buf := make([]byte, 4096)
	hear := func(want string) {
		t.Helper()
		_ = here.SetReadDeadline(time.Now().Add(5 * time.Second))
		n, err := here.Read(buf)
		if err != nil || !strings.Contains(string(buf[:n]), want) {
			t.Fatalf("%q %v, wanted %s", buf[:n], err, want)
		}
	}
	hear(`"need_token"`)
	say(`{"do":"link"}`)
	hear(`"up"`)
	f.l = look{State: "Starting"}
	news <- struct{}{}
	hear(`"joining"`)
	_ = here.Close()
	select {
	case <-over:
	case <-time.After(5 * time.Second):
		t.Fatal("it stays when ZyperOS is gone")
	}
	if f.closes != 1 {
		t.Fatal(f.closes)
	}
}
