# ft_irc: implementation status (pseudocode)

Snapshot of branch `hadrian-24/port-args` (latest commit `1aa9f5d`, "Buffer input into lines and parse IRC messages").

So far the server accepts connections, splits incoming bytes into lines and parses each line into a command. It doesn't do anything with those commands yet: nothing is sent back to clients, and there are no channels. It builds cleanly with `-std=c++98 -Wall -Wextra -Werror`.

Files: `srcs/main.cpp`, `srcs/Server.cpp`, `srcs/Client.cpp`, `srcs/Message.cpp`, with headers in `includes/`.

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

`run()` is the heart of the server and runs forever. A single `poll()` call watches every socket at once and sleeps until one of them has something to read. If the listening socket is ready, a new client is waiting to connect. If a client socket is ready, that client either sent data or disconnected. So far only reading is watched; nothing is ever written back.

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

These functions handle a client from connection to disconnection. Clients are stored in a `std::map<int, Client>`, keyed by their socket fd. `acceptClient()` adds a new client and records its IP as its hostname. `handleClientData()` reads whatever the client sent, buffers it and pulls out every complete line. Each line is parsed and, for now, only logged, because there is no `handleCommand` yet. When `recv` returns 0 or -1, the client has gone and `removeClient()` cleans up.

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
        log "command X, N params"          # TODO: handleCommand(client, msg)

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

## Known problems in the existing code

1. **A socket error can make the loop spin at full CPU.** `Server::run()` only checks `POLLIN`. If a socket reports `POLLERR` or `POLLHUP` without `POLLIN`, it is never removed, and `poll()` keeps returning immediately for it. Check `revents & (POLLIN | POLLHUP | POLLERR)` instead.
2. **The second `fcntl` is unchecked.** If `fcntl(c, F_SETFL, O_NONBLOCK)` fails in `acceptClient()`, the client socket stays blocking. Close it and return.
3. **`_password` is never read.** GCC accepts this, but clang's `-Wunused-private-field` (the default `c++` on macOS) would fail the build under `-Werror`. The PASS command will fix this once it uses the field.
4. **No clean shutdown.** Ctrl+C skips `~Server()`, though the OS still closes the fds.
