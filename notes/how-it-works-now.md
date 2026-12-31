# How ircserv works right now (and its known bugs)

**The server listens, accepts clients, reads their bytes, cuts them into lines, parses each line and runs a first set of commands. A client that sends the right `PASS`, then `NICK` + `USER`, gets the welcome, so irssi connects. A client can also `JOIN` a channel, and leave it again with `PART`, and the other members see both. Whoever joins gets the topic and the member list. Members can read and change the topic with `TOPIC`. When a client's connection is lost, the others in its channels see a `QUIT` line. There is no channel chat and no `QUIT` command yet.**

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
2. `0` = client closed, `-1` = error → `removeClient(fd, "Connection closed")` (see Step 8).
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

### Step 8: a client leaves (`removeClient(fd, reason)`)
Called when the connection is lost (reason `Connection closed`) and by `disconnect()` (for example `Password incorrect`).
1. Finds the client. Already removed → nothing to do.
2. Builds the line `:bob!bob@127.0.0.1 QUIT :<reason>` now, while the `Client` still exists.
3. Goes through all channels. If bob is a member: removes him, then adds the fds of the remaining members to `recipients`. A channel with nobody left is deleted.
4. Sends the `QUIT` line to everyone in `recipients`. It is a `std::set<int>`, so someone who shares two channels with bob gets the line only once.
5. `close(fd)`, print, `_clients.erase(fd)`. The fd number can now be reused by a new client, which is why bob had to leave all channels first.

The `QUIT` command doesn't exist yet: it answers `421`.
When the server object is destroyed, `~Server()` closes all fds. (Ctrl+C skips that, but the OS closes them anyway.)

### Step 9: running the command (`Commands.cpp`)
1. `handleCommand()` first checks registration: before the welcome, only `CAP`, `PASS`, `NICK`, `USER`, `PING` and `PONG` are allowed, anything else → `451`. Then it looks at `msg.command`: `CAP`, `PASS`, `NICK`, `USER`, `PING`, `PRIVMSG`, `JOIN`, `PART`, `TOPIC` each have their own function. `PONG` is ignored. Anything else → `421 Unknown command`.
2. `CAP LS` → answers "no capabilities", so irssi doesn't wait.
3. `PASS pw` → correct: remembered in the `Client`. Wrong: `464`, then `disconnect()` sends `ERROR :Closing Link: ...` and calls `removeClient(fd, reason)`.
4. `NICK bob` / `USER bob 0 * :Bob` → saved in the `Client`. A nick that is already taken (upper/lower case doesn't matter) → `433`. After each one, `tryRegister()` checks: nick and username both set? No correct `PASS` before → `464` and disconnect. Otherwise → `registered = true` and send `001`–`004` + `422` (welcome). `NICK` after that is ignored for now.
5. `PING x` → `PONG x`, so irssi stays connected.
6. `PRIVMSG bob :hi` → `findClientByNick()` finds `bob` and the message is sent to him. Nobody with that nick → `401`, no target → `411`, no text → `412`.
7. Every reply goes through `sendTo()`, which adds `\r\n` and calls `send()` directly. `sendNumeric()` builds `:ircserv <code> <nick or *> <text>`.

### Step 10: joining a channel (`cmdJoin`, `Commands.cpp`)
The server keeps its channels in `std::map<std::string, Channel> _channels`, with the name as the key. A `Channel` (`Channel.cpp`) only holds data: name, topic, and the fds of its members and operators.

`JOIN #42`:
1. No channel name → ignored. (Not registered → `451`, already handled in `handleCommand()`.)
2. `#42` doesn't exist yet → create it, add the client as a member, then make it operator.
3. `#42` already exists → add the client as a normal member.
4. Send `:bob!bob@127.0.0.1 JOIN #42` to every member with `sendToChannel()`, bob included. irssi opens the channel window when it gets this line.
5. If the channel has a topic, send it to bob only (`332`).
6. `sendNames()` sends the member list to bob only: `353` (`= #42 :@alice bob`, `@` = operator), then `366` (end of list). irssi fills its nick list from it.

`PRIVMSG #42 :hi` doesn't work yet: the server looks for a client called `#42` and answers `401`.

`sendNames(client, channel)` loops over the member fds, finds each nick in `_clients` and puts `@` in front of operators. The `NAMES` command can use it later.

`sendToChannel(channel, line, exceptFd)` loops over the member fds, finds each `Client` in `_clients` and calls `sendTo()`. `exceptFd` is skipped; the default `-1` skips nobody. `PRIVMSG` will use it so the sender gets no copy.

### Step 11: leaving a channel (`cmdPart`, `Commands.cpp`)
`PART #42 :bye` (the reason is optional):
1. No channel name → `461`.
2. Channel doesn't exist → `403`. Client is not in it → `442`.
3. Send `:bob!bob@127.0.0.1 PART #42 :bye` to every member. This comes **before** removing bob, so he gets it too and irssi closes the window.
4. Remove bob from the members (and operators).
5. Nobody left → delete the channel. The next one to join creates it again and becomes operator.

### Step 12: the topic (`cmdTopic`, `Commands.cpp`)
1. No channel name → `461`. Channel doesn't exist → `403`. Client is not in it → `442`.
2. `TOPIC #42` → shows the topic, only to this client: `332`, or `331` if there is none.
3. `TOPIC #42 :hello` → saves the new topic and sends `:bob!bob@127.0.0.1 TOPIC #42 :hello` to every member, bob included.
4. `TOPIC #42 :` → the same, but with an empty text: the topic is cleared.
5. If the channel is `+t`, only operators can do 3 and 4, others get `482`. Nothing can turn on `+t` yet (needs `MODE`), so today every member can change the topic.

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
          handleCommand → cmdPass / cmdNick / cmdJoin / ... │
             │                                              │
          sendTo → send() directly (no POLLOUT yet) ────────┘
```

---

## Part 3: known bugs in the current code

What still has to be built is in [ROADMAP.md](ROADMAP.md).

| Bug | Why it matters | Fix |
|---|---|---|
| `run()` only checks `POLLIN` | A socket with only `POLLHUP`/`POLLERR` is never removed, so `poll()` returns at once forever and the CPU runs at 100% | check `POLLIN \| POLLHUP \| POLLERR` (step 6) |
| 2nd `fcntl` in `acceptClient()` unchecked | If it fails, the client socket stays blocking and can freeze the server | if `< 0`: close it and return |
| `JOIN` twice repeats everything | all members see the `JOIN` line again | already a member: return early (step 8) |
| `JOIN` takes any name | `42` and `#a,#b` become channels; `#a` and `#A` are two channels | name check + lowercase key (step 8) |
| `sendTo()` uses `send()` directly | writes must go through `poll()` before evaluation | step 6 |
| `sendTo()` / `sendNumeric()` take `const Client&` | `queue()` changes the client, so it can't be called on a `const Client&` | change both to `Client&` (step 6) |
| An invite can outlive its client (matters from step 9) | `removeClient()` calls `removeMember()` (which also clears the invite) only for channels the client is in. If an invited client disconnects before joining, a new client with the same fd is invited too | in `removeClient()`: clear the fd from `_invited` in **every** channel (step 9) |
| No clean shutdown on Ctrl+C | `~Server()` never runs | optional: SIGINT handler sets a flag, `while (g_running)` |

