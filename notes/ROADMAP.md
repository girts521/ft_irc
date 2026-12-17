# ft_irc roadmap

What the code does today, and the known bugs, are in [implementation-status.md](implementation-status.md).

**Legend:** ✅ done · 🟡 partly done · ⬜ not started

| #     | Step                                                                               | Status                                                              |
| ----- | ---------------------------------------------------------------------------------- | ------------------------------------------------------------------- |
| 1     | Parse `<port> <password>`, ignore `SIGPIPE`                                        | ✅                                                                   |
| 2     | `Server` class with `init()`                                                       | ✅                                                                   |
| 3     | Move the loop into `Server::run()`                                                 | ✅                                                                   |
| 4     | Split the loop into `acceptClient()` / `handleClientData(fd)` / `removeClient(fd)` | ✅                                                                   |
| 5     | `Client` class + `std::map<int, Client>`                                           | ✅ only `_outBuf` missing (step 6)                                   |
| **6** | **Input buffering (lines on `\r\n`) + output buffer / `POLLOUT`**                  | **← next** 🟡 input side done, output side not started              |
| 7     | Registration: `PASS` → `NICK` → `USER` → `001` (irssi becomes "connected")         | 🟡 parser (`Message`, `parseMessage()`) ready, handlers not started |
| 8     | Messaging: `JOIN`, `PRIVMSG`, `PART`, `QUIT` + `Channel` class                     | ⬜                                                                   |
| 9     | Operator commands: `KICK`, `INVITE`, `TOPIC`, `MODE` (`i t k o l`)                 | ⬜                                                                   |
| 10    | Testing, Makefile, README                                                          | ⬜                                                                   |

Steps 1–5 restructure the code without changing behaviour. Steps 6–9 add features. Step 7 is the first one visible in irssi.

## Effort estimate

| Area | Steps | Share |
|---|---|---|
| Setup, socket, `poll` loop, class structure | 1–4 | ~15% |
| `Client` class + line buffering | 5–6 | ~10% |
| Registration (`PASS`/`NICK`/`USER`, error replies) | 7 | ~15% |
| Channels + `JOIN`/`PRIVMSG`/`PART`/`QUIT` | 8 | ~25% |
| `KICK`/`INVITE`/`TOPIC`/`MODE` (`i t k o l`) | 9 | ~20% |
| Edge cases, robustness, evaluation testing | 10 | ~15% |

Why most of the work comes after step 4:
- **Error replies:** every command needs IRC numeric error replies (for example, `NICK` needs `431`, `432` and `433`).
- **Channel state:** members, operators, topic, modes, invites, key and user limit must stay consistent through joins, parts, kicks and disconnects.
- **Partial input:** the subject tests commands sent in pieces (`nc` + Ctrl+D), so the server must buffer until it has a full line.
- **Partial output:** `send()` may not send everything at once, so each client needs an output buffer and `POLLOUT` handling.

## Plan (two people, mixed ownership)

Each person builds whole features end to end, and the work alternates so both of you touch every layer. The goal is that either of you can explain any part of the code at evaluation. Finish a phase before starting the next; the order matters, not the calendar. "#" refers to the table at the top.

| Phase | Person A | Person B | Done when |
|---|---|---|---|
| 1 ✅ | **Pair:** #3–4, loop into `Server::run()`, split accept/read/remove | | Server accepts clients and prints what they send |
| 2 🟡 | Input side (#5–6) ✅ | Output side (#6): `_outBuf`, `queue()`, `POLLOUT`, `handleClientWrite()` ⬜ | `nc` partial-input test gives one line ✅; a test greeting is sent via `POLLOUT` ⬜ |
| 3 🟡 | Message parser ✅ | Registration (#7) + numeric reply helper | Tested by hand with `nc` |
| 4 | **Together:** connect parser + registration | | **irssi connects and shows the welcome** |
| 5 | `Channel` class + `JOIN` (#8) | `PRIVMSG` to users, then to channels (#8) | Two irssi users chat in `#42` |
| 6 | `PART`, `QUIT`, cleanup on disconnect (#8) | `PING`/`PONG`, `NICK` change while connected | Users leave/rejoin, server never crashes |
| 7 | `KICK`, `INVITE` (#9) | `TOPIC` (#9) | Operator commands work, `482` for non-operators |
| 8 | `MODE` `i` `t` `k` (#9) | `MODE` `o` `l` (#9) | All five flags work and show in `MODE #42` |
| 9 | Test B's features | Test A's features | Each person tried to break the other's code |
| 10 | **Together:** evaluation checklist below, Makefile, README | | Ready for evaluation |

### Rules
1. **The other person reviews every merge.** If you can't explain the other's code, ask before approving.
2. **Agree on shared helpers early:** `queue()`/`sendTo()`, `findClientByNick()`, `disconnect()`, and the numeric reply helper (`:server <code> <nick> ...`). Stub them in phase 2 so nobody waits on the other.
3. **Merge small and often**, at least at the end of every phase. You'll both touch `Server.cpp`, and small merges keep conflicts small.
4. **Skip the bonus** (bot, DCC file transfer) unless the mandatory part is finished early.

---

## Step 6: output side (next)

**`Client.hpp` / `Client.cpp`**
- Add `std::string _outBuf;`, copy it in the copy constructor and `operator=`.
- Add:
  ```cpp
  void               queue(const std::string &msg);   // _outBuf += msg + "\r\n"
  bool               hasPendingOutput() const;        // !_outBuf.empty()
  const std::string& getOutBuf() const;
  void               consumeOut(size_t n);            // _outBuf.erase(0, n)
  ```

**`Server.cpp`, `run()`**
- Building `pfds`: `events = POLLIN`, plus `POLLOUT` if `it->second.hasPendingOutput()`.
- After `poll()`, per client fd:
  - `revents & (POLLHUP | POLLERR)` → `removeClient(fd)`, `continue`.
  - `revents & POLLIN` → `handleClientData(fd)`.
  - `revents & POLLOUT` → `handleClientWrite(fd)`, only if `_clients.find(fd) != _clients.end()` (the read may have removed it).

**`Server.cpp`, new `handleClientWrite(fd)`** (+ declare in `Server.hpp`)
```cpp
std::map<int, Client>::iterator it = _clients.find(fd);
if (it == _clients.end())
    return;
Client &c = it->second;
ssize_t m = send(fd, c.getOutBuf().data(), c.getOutBuf().size(), 0);
if (m <= 0) { removeClient(fd); return; }
c.consumeOut(static_cast<size_t>(m));   // no loop, no errno
```

**Quick test:** temporarily `client.queue("Hello from ircserv");` in `acceptClient()`. `nc -C localhost 6667` must show it. Then remove it; step 7 sends `001` instead.

**After that:** replace the logging in `handleClientData()` with `handleCommand(client, msg)`.

**Later, once QUIT/KICK touch other clients:** don't erase clients in the middle of the loop. Mark them `closing` and remove them after the loop.

## Step 7: registration and messaging (person A)

| Status | Command | Must handle |
|---|---|---|
| ⬜ | `CAP LS` (sent by irssi) | ignore or answer, must not crash |
| ⬜ | `PASS` | wrong → `464` + `ERROR :Closing Link: <host> (Password incorrect)` + disconnect; after registering → `462` |
| ⬜ | `NICK` | missing `431`, invalid `432` (max 30 chars), taken `433`; broadcast nick change |
| ⬜ | `USER` | missing params `461`; again → `462` |
| ⬜ | Welcome `001` (+ `002`–`005`) | only after PASS + NICK + USER; `005` = ISUPPORT (`NICKLEN=30 CHANTYPES=# PREFIX=(o)@ CHANMODES=,k,l,it`) |
| ⬜ | Commands before registration | `451` |
| ⬜ | `PRIVMSG nick` | `401`, `411`, `412` |
| ⬜ | `PRIVMSG #chan` | to all members except sender; `403`, `404` |
| ⬜ | `PING` → `PONG` | |
| ⬜ | `QUIT` | broadcast to shared channels, remove everywhere |
| ⬜ | Unknown command | `421` |

## Steps 8–9: channels and operators (person B)

`Channel` class: `name`, `topic`, `members`, `operators`, `invited`, modes `i`/`t`/`k`/`l`. Stored in `Server` as `std::map<std::string, Channel> _channels`.

| Status | Command | Must handle |
|---|---|---|
| ⬜ | `JOIN` | create channel, first user = operator; `+i` `473`, `+k` `475`, `+l` `471`; send `JOIN`, `332`, `353`, `366` |
| ⬜ | `PART` | `403`, `442`; broadcast; delete empty channel |
| ⬜ | `KICK` | `482`, `441`, `442`; broadcast incl. kicked user |
| ⬜ | `INVITE` | `401`, `442`, `443`, `482` if `+i`; `341`; remember invite |
| ⬜ | `TOPIC` | view `331`/`332`; change → `482` if `+t` and not op |
| ⬜ | `MODE #chan` (view) | `324` |
| ⬜ | `MODE +i / -i` | |
| ⬜ | `MODE +t / -t` | |
| ⬜ | `MODE +k <key> / -k` | |
| ⬜ | `MODE +o <nick> / -o <nick>` | `441` if not in channel |
| ⬜ | `MODE +l <n> / -l` | reject an invalid number |

## Step 10: evaluation checklist

| Status | Task |
|---|---|
| ⬜ | `nc` partial data test (`com^Dman^Dd`) |
| ⬜ | Kill a client mid-message (Ctrl+C in nc) → server survives |
| ⬜ | Many clients at once, one disconnects while others chat |
| ⬜ | `valgrind`: no leaks, no fd leaks (`ls /proc/<pid>/fd`) |
| ⬜ | Clean exit on `SIGINT` (optional): handler sets a flag, `while (g_running)` |
| ⬜ | Build on a school machine (and with clang) with `-Wall -Wextra -Werror -std=c++98` |
| ⬜ | Makefile: `$(NAME)`, `all`, `clean`, `fclean`, `re`, no relinking |
| ⬜ | `README.md`: italic first line with logins, Description, Instructions, Resources + AI usage |

## Testing with irssi

```
sudo systemctl stop ngircd  # free port 6667 if ngircd runs
./ircserv 6667 pw          # terminal 1
irssi                      # terminal 2
/connect -notls localhost 6667 pw
```

- `/quote <RAW LINE>` sends any raw IRC line, even before the server has sent `001`.
- `/rawlog open ~/.irssi/raw.log` logs every line in both directions (`<<` received, `>>` sent). Keep it inside `~/.irssi`: Ubuntu's AppArmor profile for irssi blocks writing elsewhere.
- `nc -C localhost 6667` is a raw client: you type IRC lines yourself, and `-C` sends `\r\n` line endings.
