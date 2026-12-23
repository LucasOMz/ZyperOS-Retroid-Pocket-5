// SPDX-License-Identifier: GPL-3.0-only

package main

import (
	"bufio"
	"io"
	"os"
	"path/filepath"
	"time"
)

// What Tailscale's library says of itself, and nothing it decides here
type look struct {
	State   string // ipn.State's name
	Link    string // where a phone signs in
	Refused bool   // the auth key was
	Me      me
	Devices []device
}

// The library (tunnel.go)
type backend interface {
	// Start joins with what is on the card, an auth key if there is one, at
	// the player's own server if there is one. Again, it starts over.
	Start(server, key string) error
	Look() look
	// Login asks for a link
	Login()
	// Logout takes this device off the network
	Logout()
	Close()
}

const (
	// With no answer for this long, the page says so
	silent = 20 * time.Second
	// Who is online comes by itself; when each was last seen does not
	tick = 60 * time.Second

	// In the service's folder: that the player is signed in, which ZyperOS
	// reads too, and their own server
	signedFile = "signed-in"
	serverFile = "server"
)

type session struct {
	b       backend
	dir     string
	server  string
	signed  bool // it has been on the network, with what is on the card
	asked   bool // the player signs in now
	linked  bool // and a link was asked for
	started bool
	stopped bool // the player stopped a new sign-in, and the one before had ended
	since   time.Time
	broken  bool
	refused bool
	done    bool
}

func newSession(b backend, dir string) *session {
	_, err := os.Stat(filepath.Join(dir, signedFile))
	server, _ := os.ReadFile(filepath.Join(dir, serverFile))
	return &session{b: b, dir: dir, signed: err == nil, server: string(server)}
}

func (s *session) begin(now time.Time) {
	if s.signed {
		s.start("", now)
	}
}

func (s *session) start(key string, now time.Time) {
	s.since = now
	s.refused, s.stopped = false, false
	s.started = true
	s.broken = s.b.Start(s.server, key) != nil
}

func (s *session) do(c cmd, now time.Time) {
	switch c.Do {
	case "link", "token":
		if s.server != c.Server {
			// Another server knows nothing of this device's key
			s.forget()
		}
		if s.server = c.Server; s.server != "" {
			_ = os.WriteFile(filepath.Join(s.dir, serverFile), []byte(s.server), 0o600)
		}
		s.asked, s.linked = true, false
		s.start(c.Token, now)
	case "cancel":
		// Closed, so that a phone that goes on with the link after all signs
		// nothing in. One that was through before the stop has.
		if s.look(now); !s.asked {
			break
		}
		if s.asked = false; !s.signed {
			s.forget()
			break
		}
		s.b.Close()
		s.started, s.stopped = false, true
	case "refresh":
		if s.broken {
			s.start("", now)
		}
	case "signout":
		if s.started {
			s.b.Logout()
		}
		s.forget()
		s.done = true
	case "quit":
		if s.started {
			s.b.Close()
		}
		s.done = true
	}
}

// forget leaves nothing of the sign-in on the card
func (s *session) forget() {
	if s.started {
		s.b.Close()
	}
	s.started, s.stopped, s.signed, s.server = false, false, false, ""
	files, _ := os.ReadDir(s.dir)
	for _, f := range files {
		_ = os.RemoveAll(filepath.Join(s.dir, f.Name()))
	}
}

func (s *session) status(now time.Time) status {
	st := s.look(now)
	st.Server = s.server
	return st
}

func (s *session) look(now time.Time) status {
	if s.stopped && !s.done {
		return status{State: ended}
	}
	if !s.started || s.done {
		return status{State: needToken}
	}
	if s.broken {
		return status{State: failed, Why: whyTunnel}
	}
	l := s.b.Look()
	st := status{State: joining, Me: l.Me, Devices: l.Devices}
	if l.Refused {
		s.refused = true
	}
	switch {
	case s.refused:
		return status{State: needToken, Why: whyToken}
	case l.State == "Running":
		if !s.signed {
			s.signed = os.WriteFile(filepath.Join(s.dir, signedFile), nil, 0o600) == nil
		}
		s.asked = false
		st.State = up
	case l.State == "NeedsLogin" && s.signed && !s.asked:
		st.State = ended
	case l.State == "NeedsLogin" && l.Link != "":
		return status{State: link, Link: l.Link}
	case l.State == "NeedsLogin" && s.signed && !s.linked:
		// The library asks by itself only for a device that is new
		s.linked = true
		s.b.Login()
	case l.State == "NeedsMachineAuth":
		st.Why = whyApprove
	case now.Sub(s.since) >= silent:
		st.Why = whyOffline
	}
	if st.State == up {
		s.since = now
	}
	return st
}

// run is the loop, until the player signs out or ZyperOS goes. news is the
// library's, for a new look at it.
func run(conn io.ReadWriter, dir string, b backend, news <-chan struct{}) {
	lines := make(chan string)
	go func() {
		in := bufio.NewScanner(conn)
		in.Buffer(make([]byte, 0, lineMax), 2*lineMax)
		for in.Scan() {
			lines <- in.Text()
		}
		close(lines)
	}()
	s := newSession(b, dir)
	s.begin(time.Now())
	said := ""
	for {
		st := s.status(time.Now())
		if line := st.line(); line != said {
			said = line
			_, _ = io.WriteString(conn, line+"\n")
		}
		if s.done {
			return
		}
		wait := tick
		if st.State == joining && st.Why == "" {
			wait = silent / 4
		}
		select {
		case line, ok := <-lines:
			if !ok {
				line = `{"do":"quit"}`
			}
			s.do(command(line), time.Now())
		case <-news:
		case <-time.After(wait):
		}
	}
}
