# How ircserv works right now (and what's missing)

**The server listens, accepts clients, reads their bytes, cuts them into lines, parses each line and runs a first set of commands. A client that sends `NICK` + `USER` gets the welcome, so irssi connects. A client can also `JOIN` a channel, but the members can't see each other or chat there yet. There's no password check and almost no error replies.**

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
6. Calls `handleCommand(client, msg)` (see Step 9). If it returns `false`, the client was removed, so the function stops right away.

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
It doesn't remove the client from its channels yet (see the known bugs).
When the server object is destroyed, `~Server()` closes all fds. (Ctrl+C skips that, but the OS closes them anyway.)

### Step 9: running the command (`Commands.cpp`)
1. `handleCommand()` looks at `msg.command`: `CAP`, `NICK`, `USER`, `PING`, `PRIVMSG`, `JOIN` each have their own function. `PASS` and `PONG` are ignored. Anything else → `421 Unknown command`.
2. `CAP LS` → answers "no capabilities", so irssi doesn't wait.
3. `NICK bob` / `USER bob 0 * :Bob` → saved in the `Client`. After each one, `tryRegister()` checks: nick and username both set? Then → `registered = true` and send `001`–`004` + `422` (welcome).
4. `PING x` → `PONG x`, so irssi stays connected.
5. `PRIVMSG bob :hi` → sent to the client called `bob` (a test helper for now).
6. Every reply goes through `sendTo()`, which adds `\r\n` and calls `send()` directly. `sendNumeric()` builds `:ircserv <code> <nick or *> <text>`.

### Step 10: joining a channel (`cmdJoin`, `Commands.cpp`)
The server keeps its channels in `std::map<std::string, Channel> _channels`, with the name as the key. A `Channel` (`Channel.cpp`) only holds data: name, topic, and the fds of its members and operators.

`JOIN #42`:
1. Client not registered, or no channel name → ignored.
2. `#42` doesn't exist yet → create it, add the client as a member, then make it operator.
3. `#42` already exists → add the client as a normal member.
4. Send `:bob!bob@127.0.0.1 JOIN #42` back to this client. irssi opens the channel window when it gets this line.

The other members get nothing, and the client gets no member list. `PRIVMSG #42 :hi` does nothing yet.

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
          handleCommand → cmdNick / cmdUser / cmdJoin / ... │
             │                                              │
          sendTo → send() directly (no POLLOUT yet) ────────┘
```

---

## Part 3: what's missing

| # | Missing | Step |
|---|---|---|
| 1 | Sending through `poll()`: `_outBuf`, `queue()`, `POLLOUT`, `handleClientWrite()`; then `sendTo()` calls `queue()` | 6 |
| 2 | `_closing` flag: close a client after its last message is sent | 6 |
| 3 | `PASS` + password check before the welcome (`461`, `462`, `464` + close) | 7 |
| 4 | `451` for commands before registration (today: `421`) | 7 |
| 5 | `NICK` errors `431`/`432`/`433`, nick check, nick change after registering | 7 |
| 6 | `USER` errors `461`/`462`, `PING` without param `409` | 7 |
| 7 | `QUIT` (today: `421`), `findClientByNick()`, optional `005` | 7 |
| 8 | rest of `JOIN` (tell the members, member list, name check, errors), `PRIVMSG` errors + channels, `PART`, `QUIT`/`NICK` broadcast, cleanup on disconnect | 8 |
| 9 | `KICK`, `INVITE`, `TOPIC`, `MODE` (`i t k o l`) | 9 |
| 10 | Testing, README, final Makefile check | 10 |

### Known bugs in the current code
| Bug | Why it matters | Fix |
|---|---|---|
| `run()` only checks `POLLIN` | A socket with only `POLLHUP`/`POLLERR` is never removed, so `poll()` returns at once forever and the CPU runs at 100% | check `POLLIN \| POLLHUP \| POLLERR` (step 6) |
| 2nd `fcntl` in `acceptClient()` unchecked | If it fails, the client socket stays blocking and can freeze the server | if `< 0`: close it and return |
| No password check | anyone can register without the password | `PASS` + check in `tryRegister()` (step 7) |
| Client stays in its channels after it disconnects | its fd number is reused, so a new client could be member or operator of a channel it never joined | in `removeClient()`: remove the fd from every channel, delete empty channels (step 8) |
| `JOIN` takes any name | `42` and `#a,#b` become channels; `#a` and `#A` are two channels | name check + lowercase key (step 8) |
| Same nick twice allowed | two clients can both be `bob`; `PRIVMSG bob` goes to both | `433` + `findClientByNick()` (step 7) |
| `sendTo()` uses `send()` directly | writes must go through `poll()` before evaluation | step 6 |
| No clean shutdown on Ctrl+C | `~Server()` never runs | optional: SIGINT handler sets a flag, `while (g_running)` |

