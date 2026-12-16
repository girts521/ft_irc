# How ircserv works right now (and what's missing)

**The server listens, accepts clients, reads their bytes, cuts them into lines and parses each line into a command. Then it only prints it. It never answers.**

---

## Part 1: what happens, step by step

### Step 1: you start it (`main.cpp`)
`./ircserv 6667 pw`
1. Checks there are exactly 2 arguments.
2. Checks the port is a number from 1 to 65535 (`strtol` plus checks).
3. Checks the password is not empty.
4. `signal(SIGPIPE, SIG_IGN)`: writing to a client that's gone would otherwise kill the whole server.
5. Creates `Server(port, password)`, calls `init()`, then `run()`. Any error is thrown and printed as `Error: ...`.

### Step 2: open the door (`Server::init()`)
1. `socket()` makes a TCP socket, the "listening socket" (`_fd`).
2. `setsockopt(SO_REUSEADDR)` means you can restart right after Ctrl+C.
3. `fcntl(_fd, F_SETFL, O_NONBLOCK)`: only `poll()` is allowed to wait.
4. `bind()` to `0.0.0.0:<port>`. Fails if the port is in use.
5. `listen(_fd, 16)`: the kernel now queues incoming connections.

### Step 3: wait for something to happen (`Server::run()`, forever)
1. Builds a list `pfds`: the listening socket first, then every client fd. All of them ask only for `POLLIN` ("tell me when I can read").
2. `poll(pfds, -1)` sleeps until at least one socket is ready.
3. Listening socket ready → a new client is waiting → `acceptClient()`.
4. Client socket ready → that client sent something (or left) → `handleClientData(fd)`.
5. Back to 1. The list is rebuilt every round, so removing a client during the loop is safe.

### Step 4: a new client arrives (`acceptClient()`)
1. `accept()` gives a new fd for this client.
2. Makes it non-blocking (`fcntl`), but the result isn't checked yet.
3. Creates `Client(fd)` and saves its IP as hostname (used later in `nick!user@host`).
4. Stores it in `std::map<int, Client> _clients`, with the fd as the key.
5. Prints `client 4 connected from 127.0.0.1`.

### Step 5: the client sends bytes (`handleClientData(fd)`)
1. `recv()` up to 512 bytes.
2. `0` = client closed, `-1` = error → `removeClient(fd)` (close + erase from map).
3. Otherwise → `client.appendData(buf, n)`.
4. `while (client.extractLine(line))` takes out every complete line.
5. `parseMessage(line, msg)` turns it into a `Message`. Empty lines are skipped.
6. Prints the command and the number of params. **This is where `handleCommand()` (step 7) goes.**

### Step 6: collecting bytes into lines (`Client::appendData` / `extractLine`)
TCP is a stream: one `recv` can hold half a command or three of them.
- `appendData` adds the bytes to `_inBuf`. If more than 4096 bytes arrive with no newline, it throws them away and keeps skipping until the next `\n` (protection against flooding).
- `extractLine` cuts up to `\n`, removes a `\r` if there is one (so `nc` without `-C` works too), and cuts the line at 510 bytes (the IRC limit).
- Example: `PA` + Ctrl+D + `SS pw\n` → one line `PASS pw`. ✅

### Step 7: understanding a line (`parseMessage`, `Message.cpp`)
`[:prefix] COMMAND param1 param2 ... [:trailing with spaces]`
- optional `:prefix` → `msg.prefix`
- command → uppercased (`nick` = `NICK`)
- params split on spaces, at most 15
- everything after ` :` is one last param, spaces included
- Example: `privmsg #a :hi there` → `PRIVMSG ["#a", "hi there"]`

### Step 8: a client leaves (`removeClient(fd)`)
`close(fd)`, print, `_clients.erase(fd)`.
When the server object is destroyed, `~Server()` closes all fds. (Ctrl+C skips that, but the OS closes them anyway.)

---

## Part 2: the picture

```
./ircserv 6667 pw
   │
main: check args, ignore SIGPIPE
   │
Server::init: socket → SO_REUSEADDR → O_NONBLOCK → bind → listen
   │
Server::run ──► poll() waits ◄─────────────────────────────┐
   │                                                        │
   ├─ listening fd ready → acceptClient → _clients[fd]      │
   │                                                        │
   └─ client fd ready → handleClientData                    │
          recv ─ 0/-1 → removeClient                        │
             │                                              │
          appendData → extractLine → parseMessage           │
             │                                              │
          print "command NICK, 1 params"  ← nothing sent ───┘
```

---

## Part 3: what's missing

| # | Missing | Step |
|---|---|---|
| 1 | Sending anything back: `_outBuf`, `queue()`, `POLLOUT`, `handleClientWrite()` | 6 |
| 2 | `_closing` flag: close a client after its last message is sent | 6 |
| 3 | `handleCommand()`: doing something with the parsed command | 7 |
| 4 | Registration: `CAP`, `PASS`, `NICK`, `USER`, `001`–`005`, `451`, `421`, `PING`, simple `QUIT` | 7 |
| 5 | `Channel` class, `JOIN`, `PRIVMSG`, `PART`, `QUIT` broadcast, cleanup on disconnect | 8 |
| 6 | `KICK`, `INVITE`, `TOPIC`, `MODE` (`i t k o l`) | 9 |
| 7 | Testing, README, final Makefile check | 10 |

### Known bugs in the current code
| Bug | Why it matters | Fix |
|---|---|---|
| `run()` only checks `POLLIN` | A socket with only `POLLHUP`/`POLLERR` is never removed, so `poll()` returns at once forever and the CPU runs at 100% | check `POLLIN \| POLLHUP \| POLLERR` (step 6) |
| 2nd `fcntl` in `acceptClient()` unchecked | If it fails, the client socket stays blocking and can freeze the server | if `< 0`: close it and return |
| `_password` never used | clang's `-Wunused-private-field` + `-Werror` = build fails on macOS | fixed automatically by `PASS` (step 7) |
| No clean shutdown on Ctrl+C | `~Server()` never runs | optional: SIGINT handler sets a flag, `while (g_running)` |

