# ft_irc: implementation status (pseudocode)

Last update: 22 Dec, after the first version of `JOIN`.

The server accepts connections, splits incoming bytes into lines, parses each line and runs a first set of commands (`CAP`, `NICK`, `USER`, `PING`, a test `PRIVMSG`, a first `JOIN`). A client that sends `NICK` + `USER` gets the welcome `001`–`004`, so irssi connects. There is no password check, no error replies for NICK/USER and no QUIT. A client can `JOIN` a channel: the server creates it, remembers the member and sends the `JOIN` line back. Other members are not told, and messages to a channel do not work yet. Replies are sent with a direct `send()`, not through `POLLOUT` yet. It builds cleanly with `-std=c++98 -Wall -Wextra -Werror` (g++ and clang++).

Files: `srcs/main.cpp`, `srcs/Server.cpp`, `srcs/Client.cpp`, `srcs/Message.cpp`, `srcs/Commands.cpp`, `srcs/Channel.cpp`, with headers in `includes/`.

---

## 1. Startup: `srcs/main.cpp`

`main` is the entry point for `./ircserv <port> <password>`. It rejects bad input before any socket is opened: the port must be a whole number from 1 to 65535, and the password can't be empty. It ignores `SIGPIPE`, because otherwise writing to a client that has already disconnected would kill the whole server. Then it creates the `Server`, sets it up and starts it. Any setup error is thrown as an exception and printed here.

```
main(argc, argv):
    if argc != 3                          → print usage, exit 1
    port = strtol(argv[1])
    if not a whole number, or overflows, or not in 1..65535
                                          → "Invalid port", exit 1
    password = argv[2]
    if password is empty                  → error, exit 1

    ignore SIGPIPE        # sending to a dead socket returns -1 instead of killing the server

    try:
        server = Server(port, password)
        server.init()
        server.run()      # never returns
    catch exception e:
        print "Error: " + e.what(), exit 1
```

## 2. Listening socket: `Server::init()` (`srcs/Server.cpp`)

`init()` creates the listening socket, which clients connect to. Each system call is checked, and a failure throws with the `errno` message (for example `bind: Address already in use`). `SO_REUSEADDR` lets you restart the server straight after Ctrl+C instead of waiting about a minute for the port to be released. The socket is made non-blocking because the subject allows only `poll()` to block.

```
init():
    _fd = socket(IPv4, TCP)               or throw "socket: <errno>"
    setsockopt(_fd, SO_REUSEADDR)         # so the server can restart right away
    fcntl(_fd, O_NONBLOCK)                # only poll() is allowed to block
    addr = 0.0.0.0 : port (network byte order)
    bind(_fd, addr)                       or throw   # fails if the port is in use
    listen(_fd, backlog = 16)             or throw
```

## 3. Main loop: `Server::run()` (`srcs/Server.cpp`)

`run()` is the heart of the server and runs forever. A single `poll()` call watches every socket at once and sleeps until one of them has something to read. If the listening socket is ready, a new client is waiting to connect. If a client socket is ready, that client either sent data or disconnected. So far only reading is watched. Replies are sent directly from the command handlers (section 7).

```
run():
    loop forever:
        pfds = [ {_fd, POLLIN} ]
        for each fd in _clients:
            pfds.add({fd, POLLIN})        # read events only, no POLLOUT

        if poll(pfds, wait forever) < 0:
            if EINTR: continue
            else: throw

        if pfds[0] can be read:   acceptClient()
        for each client entry i:
            if pfds[i] can be read:  handleClientData(pfds[i].fd)
```

The `pfds` list is rebuilt from `_clients` on every pass. That makes it safe to remove a client while looping, because only the old copy is being walked.

## 4. Connection lifecycle (`srcs/Server.cpp`)

These functions handle a client from connection to disconnection. Clients are stored in a `std::map<int, Client>`, keyed by their socket fd. `acceptClient()` adds a new client and records its IP as its hostname. `handleClientData()` reads whatever the client sent, buffers it and pulls out every complete line. Each line is logged, parsed and passed to `handleCommand()` (section 7). When `recv` returns 0 or -1, the client has gone and `removeClient()` cleans up.

```
acceptClient():
    c = accept(_fd, &addr)
    if c >= 0:
        set c to O_NONBLOCK               # return value not checked
        client = Client(c)
        client.hostname = inet_ntoa(addr) # client's IP, used in nick!user@host
        _clients[c] = client
        log "client c connected from <ip>"

handleClientData(fd):
    n = recv(fd, buf[512])
    if n <= 0:  removeClient(fd); return  # 0 = peer closed, -1 = error
    client = _clients[fd]
    client.appendData(buf, n)
    while client.extractLine(line):
        log "<< fd: line"
        if not parseMessage(line, msg): continue   # empty line, skip it
        if not handleCommand(client, msg): return  # false = client was removed, stop using it

removeClient(fd):
    close(fd); log; _clients.erase(fd)

~Server():
    close every client fd, then close _fd
```

## 5. Per-client state and line buffering: `srcs/Client.cpp`

`Client` holds everything the server knows about one connection: its fd, its identity (nick, username, realname, hostname), its registration flags and its input buffer. The buffer is needed because TCP is a byte stream, not a message stream: one `recv` can contain half a command or several. `appendData()` collects bytes and `extractLine()` hands out one complete line at a time. If a client sends more than 4096 bytes without a newline, the buffer is thrown away so that client can't use up the server's memory.

```
Client:
    fd, inBuf, nick, username, realname, hostname
    passOk = false, registered = false, discarding = false
    getters/setters for each field (canonical form: default, copy, assign, destructor)

appendData(data, n):
    if discarding:                        # still dropping an over-long line
        if no '\n' in data: return
        skip data up to and including '\n'; discarding = false
    inBuf += data
    if inBuf > 4096 bytes and has no '\n':
        clear inBuf; discarding = true    # protects memory against a flooding client

extractLine(out line) -> bool:
    if no '\n' in inBuf: return false
    line = inBuf[0 .. '\n'); remove it from inBuf
    strip a trailing '\r'                 # accepts both \r\n and a bare \n (nc)
    cut line to 510 bytes                 # IRC limit of 512 including \r\n
    return true

getPrefix():  return nick + "!" + username + "@" + hostname
```

## 6. Parsing a message: `srcs/Message.cpp`

`parseMessage()` turns one raw line into a `Message` struct that command handlers can use easily. An IRC line looks like `[:prefix] COMMAND param1 param2 ... [:trailing text]`. The command is uppercased, because IRC commands are case-insensitive. Everything after ` :` is kept as one last parameter, spaces included, which is how message text and real names are sent. Following the IRC standard, there are at most 15 parameters.

```
Message = { prefix, command, params[] }

parseMessage(line, msg) -> bool:
    clear msg; skip spaces
    if line starts with ':':  msg.prefix = next word
    if nothing is left:       return false
    msg.command = UPPERCASE(next word)
    loop:
        skip spaces; stop at end of line
        if char is ':'  OR  already have 14 params:
            params.add(rest of line, without the ':')   # trailing param, may contain spaces or be empty
            stop
        params.add(next word)
    return true
```

Example: `"privmsg #a :hi :) there"` becomes `PRIVMSG ["#a", "hi :) there"]`.

---

## 7. Commands: `srcs/Commands.cpp`

All handlers are `Server` member functions. Each returns `bool`: `false` means the client was removed and the caller must stop using its `Client&` (no handler returns `false` yet). `SERVER_NAME` (`"ircserv"`) and `SERVER_VERSION` (`"1.0"`) are `#define`s in `Server.hpp`.

```
sendTo(client, line):                     # the ONLY place that calls send()
    log ">> fd: line"
    send(fd, line + "\r\n")              # step 6: replace with client.queue(line)

sendNumeric(client, code, text):
    sendTo(client, ":ircserv <code> <nick or *> <text>")

handleCommand(client, msg):
    CAP → cmdCap   NICK → cmdNick   USER → cmdUser   PING → cmdPing   PRIVMSG → cmdPrivmsg   JOIN → cmdJoin
    PASS, PONG → ignored
    anything else → 421 "<cmd> :Unknown command"

cmdCap:   "CAP LS" → ":ircserv CAP * LS :"  (no capabilities)
cmdNick:  no param or already registered → ignore; else setNick, tryRegister
cmdUser:  < 4 params or already registered → ignore; else set username + realname, tryRegister
tryRegister:
    if registered, or nick empty, or username empty → wait
    setRegistered(true)
    send 001 002 003 004 + 422 (no MOTD)
cmdPing:  no param → ignore; else ":ircserv PONG ircserv :<param>"
cmdPrivmsg (test helper):
    not registered or < 2 params → ignore
    every client whose nick == target (exact match) gets ":<prefix> PRIVMSG <target> :<text>"
    # a target like "#42" matches no nick, so nothing is sent
cmdJoin:
    not registered or no param → ignore
    name = params[0]                         # used as it is: no name check, no lowercase, no split on ','
    if name not in _channels:
        _channels[name] = Channel(name)
        addMember(fd), then addOperator(fd)  # first one in is operator
    else:
        addMember(fd)
    send ":<prefix> JOIN <name>" to this client only
```

---

## 8. Channels: `srcs/Channel.cpp`

`Channel` holds the data of one channel. It does not send anything and does not know about `Client` or `Server`. Members are stored as fds, so a nick change does not affect the channel.

```
Channel:
    name, topic
    members    = set of fds
    operators  = set of fds, always members too
    invited    = set of fds               # step 9
    invitedOnly = false                   # +i, step 9
    topicRestricted = false               # +t, step 9
    (canonical form: default, copy, assign, destructor; plus Channel(name))

addMember(fd):       members.add(fd); invited.remove(fd)     # the invite is used up
removeMember(fd):    members.remove(fd); operators.remove(fd)
hasMember(fd), hasNoMembers(), getMemberCount(), getMembers()

addOperator(fd):     if hasMember(fd): operators.add(fd)     # does nothing for a non-member
removeOperator(fd):  operators.remove(fd)                    # stays a member
isOperator(fd)

getName(), getTopic(), setTopic(topic)
```

When you use it, add the member first: `addMember(fd)`, then `addOperator(fd)`. In the other order the first user does not become operator.

`Server` keeps all channels in `std::map<std::string, Channel> _channels`, with the channel name as the key.

These rules are not in the class. `Server` must apply them:
- ✅ the first person to join becomes operator (`cmdJoin`)
- ⬜ an empty channel is deleted (`hasNoMembers()`)
- ⬜ names are compared in lowercase
- ⬜ a client is removed from every channel when it disconnects

**Not there yet**
- `Server`: `broadcast()`, `findChannel()`, the rest of `JOIN` (listed in [ROADMAP.md](ROADMAP.md)), and all other channel commands (`PRIVMSG #chan`, `PART`, `TOPIC`, ...).
- Step 9 in `Channel`: `_key` (`+k`), `_limit` (`+l`), and getters/setters for the invite list, `+i` and `+t`.

## Known problems in the existing code

1. **A socket error can make the loop spin at full CPU.** `Server::run()` only checks `POLLIN`. If a socket reports `POLLERR` or `POLLHUP` without `POLLIN`, it is never removed, and `poll()` keeps returning immediately for it. Check `revents & (POLLIN | POLLHUP | POLLERR)` instead.
2. **The second `fcntl` is unchecked.** If `fcntl(c, F_SETFL, O_NONBLOCK)` fails in `acceptClient()`, the client socket stays blocking. Close it and return.
3. **No password check.** `PASS` is ignored, so anyone can register without the password. `_password` is never read (clang doesn't warn today because `Server` is split over two `.cpp` files, but it's still unused).
4. **No clean shutdown.** Ctrl+C skips `~Server()`, though the OS still closes the fds.
5. **`sendTo()` calls `send()` directly.** Fine for testing on localhost, but every write must go through `poll()`/`POLLOUT` before evaluation (step 6).
6. **`sendTo()` / `sendNumeric()` take `const Client&`.** Once they call `queue()`, which changes the client, they must take `Client&`.
7. **No nick checks.** Two clients can have the same nick, and any text is accepted as a nick.
8. **A client that disconnects stays in its channels.** `removeClient()` does not touch `_channels`. The fd stays in the member list, and in the operator list too if the client was operator. The system gives the same fd number to a later client, so that client would be a member, or even operator, of a channel it never joined. The channel is also never deleted. Fix: in `removeClient()`, remove the fd from every channel and delete the empty ones.
9. **`JOIN` accepts any name.** `42` and `#a,#b` become channels, and `#a` and `#A` are two different ones.
10. **An invite can outlive its client (matters from step 9).** `Channel::removeMember()` does not touch `_invited`. If an invited client disconnects before joining, its fd stays in the list, and a new client that gets the same fd number would be invited too. On disconnect, remove the fd from `_invited` in **every** channel, not only the ones the client is in.
