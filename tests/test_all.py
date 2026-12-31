#!/usr/bin/env python3
"""Tests everything ircserv should do, and lists what is still missing.

Usage:  python3 tests/test_all.py         (it runs make first)
        python3 tests/test_all.py -v      (also shows why each TODO fails)

  OK      works
  TODO    not written yet
  BROKEN  was marked as done, but fails now: fix this first

Every test starts its own server, so tests can't disturb each other.
When you finish a feature, change its @todo to @done. From then on the
script reports BROKEN if it ever stops working.
Exit code: 0 if nothing is BROKEN, 1 otherwise.
"""
import os
import re
import socket
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BIN = os.path.join(ROOT, "ircserv")
PASSWORD = "secret"
VERBOSE = "-v" in sys.argv[1:]
TESTS = []          # (section, name, is_done, function)
SECTION = ""


# ---------------------------------------------------------------- helpers

def section(name):
    global SECTION
    SECTION = name


def done(name):
    return lambda f: TESTS.append((SECTION, name, True, f))


def todo(name):
    return lambda f: TESTS.append((SECTION, name, False, f))


class Failed(Exception):
    pass


def check(ok, why):
    if not ok:
        raise Failed(why)


class Conn:
    """One client. Every line it receives is a string without \\r\\n."""
    count = 0

    def __init__(self, port, rcvbuf=None):
        self.sock = socket.socket()
        if rcvbuf:
            self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, rcvbuf)
        self.sock.settimeout(2)
        self.sock.connect(("127.0.0.1", port))
        self.buf = b""
        self.closed = False

    def raw(self, data):
        try:
            self.sock.sendall(data)
        except OSError:
            self.closed = True

    def read(self, timeout=2):
        """Everything received so far. Sends a PING and reads up to its PONG,
        so there is no need to guess how long to wait."""
        Conn.count += 1
        token = "sync%d" % Conn.count
        self.raw(("PING %s\r\n" % token).encode())
        self.sock.settimeout(timeout)
        lines = []
        while True:
            while b"\n" in self.buf:
                line, self.buf = self.buf.split(b"\n", 1)
                line = line.rstrip(b"\r").decode("utf-8", "replace")
                if " PONG " in line and line.endswith(token):
                    return lines
                lines.append(line)
            try:
                data = self.sock.recv(65536)
            except socket.timeout:
                raise Failed("no answer to PING, got %r" % lines[-3:])
            except OSError:
                data = b""
            if not data:
                self.closed = True
                return lines
            self.buf += data

    def cmd(self, *commands):
        """Send commands, return the lines this client gets back."""
        self.raw("".join(c + "\r\n" for c in commands).encode())
        return self.read()

    def drop(self):
        """Lose the connection without QUIT."""
        self.sock.close()
        time.sleep(0.05)


class Server:
    def __init__(self):
        with socket.socket() as s:      # ask the system for a free port
            s.bind(("127.0.0.1", 0))
            self.port = s.getsockname()[1]
        self.conns = []
        self.proc = subprocess.Popen([BIN, str(self.port), PASSWORD],
                                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        for _ in range(100):
            try:
                socket.create_connection(("127.0.0.1", self.port), 1).close()
                break
            except OSError:
                time.sleep(0.02)
        else:
            self.stop()
            raise Failed("server does not accept connections")
        time.sleep(0.02)

    def conn(self, **kw):
        """A client that has not sent anything yet."""
        c = Conn(self.port, **kw)
        self.conns.append(c)
        return c

    def user(self, nick, *channels, **kw):
        """A registered client, already in the given channels."""
        c = self.conn(**kw)
        got = c.cmd("PASS " + PASSWORD, "NICK " + nick, "USER %s 0 * :%s" % (nick, nick))
        check(has(got, "001"), "%s could not register, got %r" % (nick, got))
        for ch in channels:
            got = c.cmd("JOIN " + ch)
            check(any(" JOIN " in l and l.startswith(":%s!" % nick) for l in got),
                  "%s could not join %s, got %r" % (nick, ch, got))
        return c

    def room(self, *nicks):
        """Clients that are all in #42. The first one is the operator."""
        conns = [self.user(n, "#42") for n in nicks]
        for c in conns:
            c.read()
        return conns

    def alive(self):
        return self.proc.poll() is None

    def stop(self):
        for c in self.conns:
            c.sock.close()
        self.proc.kill()
        self.proc.wait()


def has(lines, code):
    """Is there a numeric reply with this code?"""
    return any(re.match(r":\S+ %s " % code, l) for l in lines)


def saw(lines, nick, text):
    """Is there a line sent by nick that starts with text? (':' ignored)"""
    want = text.replace(":", "")
    for l in lines:
        m = re.match(r":%s!\S+ (.*)" % re.escape(nick), l)
        if m and (m.group(1).replace(":", "") + " ").startswith(want + " "):
            return True
    return False


def expect(lines, code):
    check(has(lines, code), "expected %s, got %r" % (code, lines))


def expect_saw(lines, nick, text):
    check(saw(lines, nick, text), "expected '%s' from %s, got %r" % (text, nick, lines))


def expect_nothing(lines):
    check(not lines, "expected nothing, got %r" % lines)


# ------------------------------------------------------------------ tests

section("Startup and build")


@done("wrong arguments are refused")
def _(s):
    for args in ([], ["6667"], ["abc", "pw"], ["0", "pw"], ["70000", "pw"],
                 ["6667x", "pw"], ["6667", ""], ["6667", "pw", "extra"]):
        try:
            r = subprocess.run([BIN] + args, stdout=subprocess.DEVNULL,
                               stderr=subprocess.DEVNULL, timeout=1)
        except subprocess.TimeoutExpired:
            raise Failed("server started with %r" % args)
        check(r.returncode == 1, "exit code %d with %r" % (r.returncode, args))


@done("make does not relink")
def _(s):
    r = subprocess.run(["make", "-q"], cwd=ROOT, stdout=subprocess.DEVNULL,
                       stderr=subprocess.DEVNULL)
    check(r.returncode == 0, "a second make would build something again")


@todo("README.md exists")
def _(s):
    check(os.path.isfile(os.path.join(ROOT, "README.md")), "no README.md")


section("Connection and input")


@done("command sent in pieces")
def _(s):
    c = s.conn()
    for part in (b"CA", b"P L", b"S\r\n"):
        c.raw(part)
        time.sleep(0.03)
    got = c.read()
    check(any("CAP * LS" in l for l in got), "got %r" % got)


@done("several commands at once, \\n without \\r")
def _(s):
    c = s.conn()
    c.raw(("PASS %s\nNICK alice\nUSER alice 0 * :Alice\n" % PASSWORD).encode())
    expect(c.read(), "001")


@done("a very long line does not break the server")
def _(s):
    c = s.conn()
    c.raw(b"x" * 20000 + b"\r\n")
    c.read()
    s.user("bob")


@done("client leaves in the middle of a command")
def _(s):
    a = s.user("alice")
    c = s.conn()
    c.raw(b"NICK bo")
    c.drop()
    a.read()


@done("30 clients at the same time")
def _(s):
    users = [s.user("user%d" % i) for i in range(30)]
    users[3].drop()
    users[0].cmd("PRIVMSG user29 :hi")
    expect_saw(users[29].read(), "user0", "PRIVMSG user29 :hi")


@todo("slow client gets everything (_outBuf + POLLOUT)")
def _(s):
    slow = s.user("slow", rcvbuf=4096)
    a = s.user("alice")
    total = 20000
    line = b"PRIVMSG slow :" + b"x" * 400 + b"\r\n"
    a.sock.settimeout(20)
    a.raw(line * total)
    a.read(timeout=20)
    try:
        got = slow.read(timeout=5)
    except Failed:
        raise Failed("output was lost: the PONG never arrived")
    n = sum("PRIVMSG slow" in l for l in got)
    check(n == total, "only %d of %d messages arrived" % (n, total))


section("Registration")


@done("CAP LS gets an answer")
def _(s):
    got = s.conn().cmd("CAP LS 302")
    check(any("CAP * LS" in l for l in got), "got %r" % got)


@done("PASS + NICK + USER -> welcome 001-004")
def _(s):
    got = s.conn().cmd("PASS " + PASSWORD, "NICK alice", "USER alice 0 * :Alice")
    for code in ("001", "002", "003", "004"):
        expect(got, code)


@done("PING -> PONG")
def _(s):
    s.user("alice")     # read() inside already waits for the PONG


@done("commands are case-insensitive")
def _(s):
    expect_saw(s.user("alice").cmd("join #42"), "alice", "JOIN #42")


@done("unknown command -> 421")
def _(s):
    expect(s.user("alice").cmd("BLABLA"), "421")


@done("JOIN before registering does not work")
def _(s):
    c = s.conn()
    c.cmd("NICK alice", "JOIN #42")
    expect(s.user("bob").cmd("PART #42"), "403")


@todo("wrong PASS -> 464 and disconnect")
def _(s):
    c = s.conn()
    got = c.cmd("PASS wrong", "NICK alice", "USER alice 0 * :Alice")
    expect(got, "464")
    check(not has(got, "001") and c.closed, "client was not disconnected")


@todo("no PASS -> no welcome")
def _(s):
    got = s.conn().cmd("NICK alice", "USER alice 0 * :Alice")
    check(not has(got, "001"), "registered without a password")


@todo("PASS without parameter -> 461")
def _(s):
    expect(s.conn().cmd("PASS"), "461")


@todo("PASS after registering -> 462")
def _(s):
    expect(s.user("alice").cmd("PASS " + PASSWORD), "462")


@todo("USER without enough parameters -> 461")
def _(s):
    expect(s.conn().cmd("USER alice"), "461")


@todo("USER after registering -> 462")
def _(s):
    expect(s.user("alice").cmd("USER a 0 * :A"), "462")


@todo("command before registering -> 451")
def _(s):
    expect(s.conn().cmd("JOIN #42"), "451")


@todo("PING without parameter -> 409")
def _(s):
    expect(s.user("alice").cmd("PING"), "409")


section("NICK")


@todo("no nick given -> 431")
def _(s):
    expect(s.conn().cmd("NICK"), "431")


@todo("invalid nick -> 432")
def _(s):
    for nick in ("1abc", "a#b", "#abc"):
        expect(s.conn().cmd("NICK " + nick), "432")


@todo("nick already taken, any case -> 433")
def _(s):
    s.user("alice")
    expect(s.conn().cmd("NICK ALICE"), "433")


@todo("nick change, seen by the channel")
def _(s):
    a, b = s.room("alice", "bob")
    expect_saw(a.cmd("NICK alicia"), "alice", "NICK alicia")
    expect_saw(b.read(), "alice", "NICK alicia")


section("JOIN")


@done("JOIN line goes to all members")
def _(s):
    a = s.user("alice")
    expect_saw(a.cmd("JOIN #42"), "alice", "JOIN #42")
    b = s.user("bob")
    expect_saw(b.cmd("JOIN #42"), "bob", "JOIN #42")
    expect_saw(a.read(), "bob", "JOIN #42")


@done("topic is sent on join (332), only to the new member")
def _(s):
    a = s.user("alice", "#42")
    a.cmd("TOPIC #42 :hello all")
    b = s.user("bob")
    got = b.cmd("JOIN #42")
    expect(got, "332")
    check(any(l.endswith(":hello all") for l in got), "wrong topic: %r" % got)
    check(not has(a.read(), "332"), "alice got 332 too")


@todo("member list 353 + 366, @ before operators")
def _(s):
    s.user("alice", "#42")
    got = s.user("bob").cmd("JOIN #42")
    expect(got, "353")
    expect(got, "366")
    names = " ".join(l.split(":", 2)[-1] for l in got if " 353 " in l).split()
    check("@alice" in names and "bob" in names, "wrong list: %r" % names)


@todo("joining twice does nothing")
def _(s):
    a, b = s.room("alice", "bob")
    b.cmd("JOIN #42")
    expect_nothing(a.read())


@todo("#Test and #test are the same channel")
def _(s):
    a = s.user("alice", "#Test")
    s.user("bob", "#test")
    got = a.read()
    check(any("bob!" in l and " JOIN " in l for l in got), "alice did not see bob join")


@todo("no channel name -> 461")
def _(s):
    expect(s.user("alice").cmd("JOIN"), "461")


@todo("bad channel name -> 476")
def _(s):
    expect(s.user("alice").cmd("JOIN 42"), "476")


@todo("list: JOIN #a,#b")
def _(s):
    got = s.user("alice").cmd("JOIN #a,#b")
    expect_saw(got, "alice", "JOIN #a")
    expect_saw(got, "alice", "JOIN #b")


section("PART")


@done("PART with reason goes to all members")
def _(s):
    a, b = s.room("alice", "bob")
    expect_saw(b.cmd("PART #42 :bye bye"), "bob", "PART #42 :bye bye")
    expect_saw(a.read(), "bob", "PART #42 :bye bye")
    expect(b.cmd("PART #42"), "442")


@done("empty channel is deleted")
def _(s):
    a = s.user("alice", "#42")
    a.cmd("PART #42")
    expect(a.cmd("PART #42"), "403")


@done("errors 461, 403, 442")
def _(s):
    s.user("alice", "#42")
    b = s.user("bob")
    expect(b.cmd("PART"), "461")
    expect(b.cmd("PART #nope"), "403")
    expect(b.cmd("PART #42"), "442")


@todo("list: PART #a,#b")
def _(s):
    a = s.user("alice", "#a", "#b")
    got = a.cmd("PART #a,#b")
    expect_saw(got, "alice", "PART #a")
    expect_saw(got, "alice", "PART #b")


section("TOPIC")


@done("show, change and clear")
def _(s):
    a, b = s.room("alice", "bob")
    expect(a.cmd("TOPIC #42"), "331")
    expect_saw(a.cmd("TOPIC #42 :hello all"), "alice", "TOPIC #42 :hello all")
    expect_saw(b.read(), "alice", "TOPIC #42 :hello all")
    expect(b.cmd("TOPIC #42"), "332")
    a.cmd("TOPIC #42 :")
    expect(a.cmd("TOPIC #42"), "331")


@done("errors 461, 403, 442")
def _(s):
    s.user("alice", "#42")
    b = s.user("bob")
    expect(b.cmd("TOPIC"), "461")
    expect(b.cmd("TOPIC #nope"), "403")
    expect(b.cmd("TOPIC #42 :hi"), "442")


section("PRIVMSG and NOTICE")


@done("PRIVMSG to a nick")
def _(s):
    a, b = s.user("alice"), s.user("bob")
    a.cmd("PRIVMSG bob :hi there")
    expect_saw(b.read(), "alice", "PRIVMSG bob :hi there")


@todo("PRIVMSG to a channel, no copy to the sender")
def _(s):
    a, b, c = s.room("alice", "bob", "carl")
    out = s.user("dave")
    own = a.cmd("PRIVMSG #42 :hi all")
    expect_saw(b.read(), "alice", "PRIVMSG #42 :hi all")
    expect_saw(c.read(), "alice", "PRIVMSG #42 :hi all")
    expect_nothing(own)
    expect_nothing(out.read())


@todo("unknown nick -> 401")
def _(s):
    expect(s.user("alice").cmd("PRIVMSG nobody :hi"), "401")


@todo("unknown channel -> 403")
def _(s):
    expect(s.user("alice").cmd("PRIVMSG #nope :hi"), "403")


@todo("not in the channel -> 404")
def _(s):
    s.user("alice", "#42")
    expect(s.user("bob").cmd("PRIVMSG #42 :hi"), "404")


@todo("no target -> 411, no text -> 412")
def _(s):
    a = s.user("alice")
    expect(a.cmd("PRIVMSG"), "411")
    expect(a.cmd("PRIVMSG alice"), "412")


@todo("NOTICE to a nick")
def _(s):
    a, b = s.user("alice"), s.user("bob")
    a.cmd("NOTICE bob :hi")
    expect_saw(b.read(), "alice", "NOTICE bob :hi")


section("QUIT and lost connections")


@todo("QUIT closes the connection, the channel sees it")
def _(s):
    a, b = s.room("alice", "bob")
    b.cmd("QUIT :bye")
    check(b.closed, "connection still open")
    check(any("bob!" in l and " QUIT" in l for l in a.read()), "alice saw no QUIT")


@todo("lost connection: the channel sees QUIT")
def _(s):
    a, b = s.room("alice", "bob")
    b.drop()
    check(any("bob!" in l and " QUIT" in l for l in a.read()), "alice saw no QUIT")


@todo("lost connection: client is removed from its channels")
def _(s):
    s.user("alice", "#42").drop()
    # bob gets the same fd number that alice had
    expect(s.user("bob").cmd("TOPIC #42"), "403")


section("Sent by irssi")


@todo("MODE #chan -> 324")
def _(s):
    expect(s.user("alice", "#42").cmd("MODE #42"), "324")


@todo("MODE #chan b -> 368")
def _(s):
    expect(s.user("alice", "#42").cmd("MODE #42 b"), "368")


@todo("WHO #chan -> 315")
def _(s):
    expect(s.user("alice", "#42").cmd("WHO #42"), "315")


@todo("NAMES #chan -> 353 + 366")
def _(s):
    got = s.user("alice", "#42").cmd("NAMES #42")
    expect(got, "353")
    expect(got, "366")


section("KICK")


@todo("operator kicks a member")
def _(s):
    a, b = s.room("alice", "bob")
    expect_saw(a.cmd("KICK #42 bob :out"), "alice", "KICK #42 bob :out")
    expect_saw(b.read(), "alice", "KICK #42 bob :out")
    expect(b.cmd("TOPIC #42"), "442")


@todo("errors 482, 441, 442")
def _(s):
    a, b = s.room("alice", "bob")
    c = s.user("carl")
    expect(b.cmd("KICK #42 alice"), "482")
    expect(a.cmd("KICK #42 carl"), "441")
    expect(c.cmd("KICK #42 bob"), "442")


section("INVITE")


@todo("INVITE -> 341, the other client gets the invite")
def _(s):
    a, b = s.user("alice", "#42"), s.user("bob")
    expect(a.cmd("INVITE bob #42"), "341")
    expect_saw(b.read(), "alice", "INVITE bob #42")


@todo("errors 401, 442, 443")
def _(s):
    a, b = s.room("alice", "bob")
    c = s.user("carl")
    expect(a.cmd("INVITE nobody #42"), "401")
    expect(c.cmd("INVITE alice #42"), "442")
    expect(a.cmd("INVITE bob #42"), "443")


section("MODE (i t k o l)")


@todo("only operators can change modes -> 482")
def _(s):
    a, b = s.room("alice", "bob")
    expect(b.cmd("MODE #42 +i"), "482")


@todo("+i: only invited clients can join (473), -i opens it")
def _(s):
    a, b, c = s.user("alice", "#42"), s.user("bob"), s.user("carl")
    expect_saw(a.cmd("MODE #42 +i"), "alice", "MODE #42 +i")
    expect(b.cmd("JOIN #42"), "473")
    a.cmd("INVITE bob #42")
    expect_saw(b.cmd("JOIN #42"), "bob", "JOIN #42")
    a.cmd("MODE #42 -i")
    expect_saw(c.cmd("JOIN #42"), "carl", "JOIN #42")


@todo("+t: only operators change the topic (482), -t opens it")
def _(s):
    a, b = s.room("alice", "bob")
    expect_saw(a.cmd("MODE #42 +t"), "alice", "MODE #42 +t")
    expect(b.cmd("TOPIC #42 :mine"), "482")
    expect_saw(a.cmd("TOPIC #42 :hello"), "alice", "TOPIC #42 :hello")
    a.cmd("MODE #42 -t")
    expect_saw(b.cmd("TOPIC #42 :mine"), "bob", "TOPIC #42 :mine")


@todo("+k: channel password (475), -k removes it")
def _(s):
    a, b, c = s.user("alice", "#42"), s.user("bob"), s.user("carl")
    a.cmd("MODE #42 +k key")
    expect(b.cmd("JOIN #42"), "475")
    expect(b.cmd("JOIN #42 wrong"), "475")
    expect_saw(b.cmd("JOIN #42 key"), "bob", "JOIN #42")
    a.cmd("MODE #42 -k key")
    expect_saw(c.cmd("JOIN #42"), "carl", "JOIN #42")


@todo("+o / -o: give and take operator rights")
def _(s):
    a, b = s.room("alice", "bob")
    a.cmd("MODE #42 +o bob")
    expect_saw(b.read(), "alice", "MODE #42 +o bob")
    expect_saw(b.cmd("MODE #42 -o alice"), "bob", "MODE #42 -o alice")
    expect(a.cmd("MODE #42 +i"), "482")


@todo("+l: member limit (471), -l removes it")
def _(s):
    a, b = s.user("alice", "#42"), s.user("bob")
    expect_saw(a.cmd("MODE #42 +l 1"), "alice", "MODE #42 +l 1")
    expect(b.cmd("JOIN #42"), "471")
    a.cmd("MODE #42 -l")
    expect_saw(b.cmd("JOIN #42"), "bob", "JOIN #42")


# -------------------------------------------------------------------- run

def run(func):
    """Returns None if the test passes, otherwise the reason."""
    server = None
    try:
        server = Server()
        func(server)
        if not server.alive():
            return "the server crashed"
    except Exception as e:
        if server and not server.alive():
            return "the server crashed"
        return str(e) or type(e).__name__
    finally:
        if server:
            server.stop()
    return None


def main():
    color = sys.stdout.isatty()

    def paint(code, text):
        return "\033[%sm%s\033[0m" % (code, text) if color else text

    build = subprocess.run(["make"], cwd=ROOT, stdout=subprocess.PIPE,
                           stderr=subprocess.STDOUT, universal_newlines=True)
    if build.returncode != 0:
        print(build.stdout)
        print(paint(31, "make failed, no tests were run"))
        return 1

    ok, missing, broken, new = 0, [], [], []
    current = None
    for sec, name, is_done, func in TESTS:
        if sec != current:
            print("\n" + paint(1, "== %s ==" % sec))
            current = sec
        why = run(func)
        if why is None:
            ok += 1
            note = "" if is_done else "   (new! change @todo to @done)"
            if not is_done:
                new.append((sec, name))
            print("  %s %s%s" % (paint(32, "OK    "), name, note))
        elif is_done:
            broken.append((sec, name))
            print("  %s %s\n           %s" % (paint(31, "BROKEN"), name, why))
        else:
            missing.append((sec, name))
            print("  %s %s" % (paint(33, "TODO  "), name))
            if VERBOSE:
                print("           " + why)
        sys.stdout.flush()

    def show(title, items):
        print("\n" + paint(1, title))
        last = None
        for sec, name in items:
            if sec != last:
                print("  " + sec)
                last = sec
            print("    [ ] " + name)

    if broken:
        show("BROKEN, FIX THESE FIRST", broken)
    if missing:
        show("STILL MISSING", missing)
    print("\n" + paint(1, "CHECK BY HAND BEFORE THE EVALUATION"))
    for item in ("irssi: connect, join, chat, kick, modes",
                 "valgrind: no leaks",
                 "nc -C with Ctrl+D: com, man, d",
                 "only one poll(), and every send() goes through POLLOUT"):
        print("    [ ] " + item)

    print("\n%d of %d tests pass: %d missing, %d broken"
          % (ok, len(TESTS), len(missing), len(broken)))
    if new:
        print("%d new since the last @done update" % len(new))
    return 1 if broken else 0


if __name__ == "__main__":
    sys.exit(main())
