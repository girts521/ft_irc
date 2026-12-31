# ft_irc roadmap

What the code does today, and the known bugs, are in [how-it-works-now.md](how-it-works-now.md). To see what works and what is missing, run `python3 tests/test_all.py`. All commands and reply codes are explained in [commands-and-codes.md](commands-and-codes.md).

Last update: 31 Dec, after adding the channel cleanup and the `QUIT` line for lost connections (`removeClient()`). This file describes that branch; the channel work is not in `main` yet.

**Legend:** ✅ done · 🟡 partly done · ⬜ not started

| #     | Step                                                                               | Status                                                              |
| ----- | ---------------------------------------------------------------------------------- | ------------------------------------------------------------------- |
| 1     | Parse `<port> <password>`, ignore `SIGPIPE`                                        | ✅                                                                   |
| 2     | `Server` class with `init()`                                                       | ✅                                                                   |
| 3     | Move the loop into `Server::run()`                                                 | ✅                                                                   |
| 4     | Split the loop into `acceptClient()` / `handleClientData(fd)` / `removeClient(fd, reason)` | ✅                                                                   |
| 5     | `Client` class + `std::map<int, Client>`                                           | ✅ only `_outBuf` / `_closing` missing (step 6)                      |
| **6** | **Input buffering (lines on `\r\n`) + output buffer / `POLLOUT`**                  | 🟡 input side done, output side not started                         |
| **7** | **Registration: `PASS` → `NICK` → `USER` → `001` (irssi becomes "connected")**     | 🟡 `Commands.cpp`: CAP/PASS/NICK/USER/PING + welcome and most errors work; `432`, nick change, QUIT missing |
| **8** | **Messaging: `JOIN`, `PRIVMSG`, `PART`, `QUIT` + `Channel` class**                 | **← now** 🟡 `Channel` class, `PART`, `TOPIC` and `sendToChannel()` work, members see who joins and leaves, `JOIN` sends the member list, a lost connection sends `QUIT` and cleans up the channels; no channel chat and no `QUIT` command yet |
| 9     | Operator commands: `KICK`, `INVITE`, `TOPIC`, `MODE` (`i t k o l`)                 | 🟡 `TOPIC` done, the rest not started                                |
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
| 5 🟡 | `Channel` class ✅ + `JOIN` 🟡 (#8) | `PRIVMSG` to users, then to channels (#8) | Two irssi users chat in `#42` |
| 6 🟡 | `PART` ✅, `QUIT` command ⬜, cleanup on disconnect ✅ (#8) | `PING`/`PONG`, `NICK` change while connected | Users leave/rejoin, server never crashes |
| 7 🟡 | `KICK`, `INVITE` (#9) | `TOPIC` ✅ (#9) | Operator commands work, `482` for non-operators |
| 8 | `MODE` `i` `t` `k` (#9) | `MODE` `o` `l` (#9) | All five flags work and show in `MODE #42` |
| 9 | Test B's features | Test A's features | Each person tried to break the other's code |
| 10 | **Together:** evaluation checklist below, Makefile, README | | Ready for evaluation |

### Rules
1. **The other person reviews every merge.** If you can't explain the other's code, ask before approving.
2. **Agree on shared helpers early:** `queue()`/`sendTo()`, `findClientByNick()`, `disconnect()`, and the numeric reply helper (`:server <code> <nick> ...`). Stub them in phase 2 so nobody waits on the other.
3. **Merge small and often**, at least at the end of every phase. You'll both touch `Server.cpp`, and small merges keep conflicts small.
4. **Skip the bonus** (bot, DCC file transfer) unless the mandatory part is finished early.

---

## Step 6: output side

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
  - `revents & (POLLHUP | POLLERR)` → `removeClient(fd, "Connection closed")`, `continue`.
  - `revents & POLLIN` → `handleClientData(fd)`.
  - `revents & POLLOUT` → `handleClientWrite(fd)`, only if `_clients.find(fd) != _clients.end()` (the read may have removed it).

**`Server.cpp`, new `handleClientWrite(fd)`** (+ declare in `Server.hpp`)
```cpp
std::map<int, Client>::iterator it = _clients.find(fd);
if (it == _clients.end())
    return;
Client &c = it->second;
ssize_t m = send(fd, c.getOutBuf().data(), c.getOutBuf().size(), 0);
if (m <= 0) { removeClient(fd, "Connection closed"); return; }
c.consumeOut(static_cast<size_t>(m));   // no loop, no errno
```

**Quick test:** temporarily `client.queue("Hello from ircserv");` in `acceptClient()`. `nc -C localhost 6667` must show it. Then remove it; step 7 sends `001` instead.

**After that:** replace the body of `Server::sendTo()` (`Commands.cpp`) with `client.queue(line)`. It is the only place that calls `send()`. (`handleCommand()` is already wired into `handleClientData()`.)

**Later, once QUIT/KICK touch other clients:** don't erase clients in the middle of the loop. Mark them `closing` and remove them after the loop.

## Step 7: registration

Code: `srcs/Commands.cpp` (`Server::` member functions). Replies go through `sendTo()` / `sendNumeric()`; `sendTo()` still calls `send()` directly until step 6 is merged.

| Status | Command | Must handle |
|---|---|---|
| ✅ | `CAP LS` (sent by irssi) | answers `CAP * LS :` (no capabilities), `CAP END` ignored |
| ✅ | `PASS` | wrong → `464` + `ERROR :Closing Link: <host> (Password incorrect)` + disconnect; no param → `461`; after registering → `462` |
| 🟡 | `NICK` | sets the nick before registering; `431`, `433` (taken, case-insensitive). Missing: `432` (max 30 chars, valid chars); nick change after registering (ignored today) |
| ✅ | `USER` | sets username + realname; `461` (< 4 params), `462` (again) |
| ✅ | Welcome `001`–`004` (+ `422` no MOTD) | sent after PASS + NICK + USER; no PASS → `464` + close. Optional, not done: `005` ISUPPORT (`NICKLEN=30 CHANTYPES=# PREFIX=(o)@ CHANMODES=,k,l,it`) |
| ✅ | Commands before registration | `451`, checked once in `handleCommand()`. Allow `QUIT` there once it exists |
| ✅ | `PING` → `PONG` | `409` without param |
| ⬜ | `QUIT` | today it answers `421`. Needs a `cmdQuit` that calls `disconnect(client, reason)`: that already sends `ERROR`, tells the channels and closes. Also allow it before registration |
| ✅ | Unknown command | `421` |
| ✅ | `findClientByNick()` | `Server` helper, returns `Client*` or `NULL`, case-insensitive; used by `NICK` (`433`) and `PRIVMSG` |
| ✅ | `disconnect()` | `Server` helper: sends `ERROR`, calls `removeClient(fd, reason)` (the channels see `QUIT :<reason>`), returns `false` |

`PRIVMSG <nick>` works, with its errors `401`/`411`/`412`. `PRIVMSG #chan` (`403`/`404`) belongs to step 8.

## Steps 8–9: channels and operators

### `Channel` class (`Channel.hpp` / `Channel.cpp`)

It only holds data. Sending stays in `Server`.

| Status | Part | Needed for |
|---|---|---|
| ✅ | name, topic, `getName()` / `getTopic()` / `setTopic()` | step 8 |
| ✅ | members (`std::set<int>` of fds): add, remove, `hasMember()`, `hasNoMembers()`, `getMemberCount()`, `getMembers()` | step 8 |
| ✅ | operators: `addOperator()` (members only), `removeOperator()`, `isOperator()` | steps 8 and 9 |
| 🟡 | `_invited`, `_invitedOnly` (`+i`), `_topicRestricted` (`+t`): fields exist; only `isTopicRestricted()` is there, the other getters/setters are missing | step 9 |
| ⬜ | `_key` (`+k`) and `_limit` (`+l`): not in the class yet | step 9 |
| ⬜ | Remove an fd from `_invited` when that client disconnects. The fd number can be reused, so a new client could get the old invite | step 9 |

### Step 8 build order

| Status | # | Build | Done when |
|---|---|---|---|
| ✅ | 1a | `Channel` class, added to the `Makefile` | builds with the project flags |
| ✅ | 1b | `std::map<std::string, Channel> _channels` in `Server` | builds with the project flags |
| 🟡 | 1c | Helpers. Done: `sendToChannel` (called `broadcast` in the plan), `sendNames`, `findClientByNick`. Missing: `toLower`, `isValidChannelName`, `findChannel` | builds with the project flags |
| 🟡 | 2 | `JOIN` for one channel. Done: create, first user = operator, `JOIN` line to all members, topic, member list. Missing: see [What `JOIN` still needs](#what-join-still-needs) | `/join #42` opens a window in irssi with `@you` in the list, and the other members see the join |
| ⬜ | 3 | `MODE #chan` → `324`, `MODE #chan b` → `368`, `WHO` → `315` | no `Unknown command` after a join |
| ⬜ | 4 | `PRIVMSG #chan` + errors | two irssi users chat in `#42` |
| ✅ | 5 | `PART`, delete empty channel | after everyone leaves, the next one to join is operator |
| 🟡 | 6 | Lost connection: `QUIT` line to shared channels, client removed from all channels, empty channels deleted ✅. Missing: the `QUIT` command | Ctrl+C in one `nc`: others see `QUIT`, no crash |
| 🟡 | 7 | `TOPIC` (read and set) ✅, `NAMES` missing (`sendNames()` is ready to use) | someone who joins later sees the topic |
| ⬜ | 8 | `NICK` change sent to shared channels | the other client sees the new nick |
| ⬜ | 9 | Lists (`JOIN #a,#b`), `NOTICE` | `nc` test |

### What `JOIN` still needs

1. ✅ Send the `JOIN` line to **all** members, not only to the client that joins (`sendToChannel()`).
2. ✅ After it, send `332` (only if there is a topic), then `353` (member list, `@` before operators) and `366` (end of list), with `sendNames()`.
3. If the client is already in the channel, do nothing. Today all members get the `JOIN` line again, and the client gets the topic and list again.
4. Check the name: `JOIN 42` works today, it must give `476`.
5. Use the lowercase name as the map key. Today `#a` and `#A` are two channels. In the `JOIN` line, send `getName()` (the name as first typed).
6. Error `461` if there is no channel name. Today it is ignored. (`451` if not registered ✅, done in `handleCommand()`.)
7. Later (build step 9): split `JOIN #a,#b`. Today it makes one channel called `#a,#b`.

### Commands

| Status | Command | Must handle |
|---|---|---|
| 🟡 | `PRIVMSG nick` / `#chan` | to a nick ✅ with `401`, `411`, `412`. Missing: to all channel members except sender; `403`, `404` |
| 🟡 | `JOIN` | create channel, first user = operator ✅; send `JOIN`, `332`, `353`, `366` ✅; `451` ✅. Missing: `461`, `476` (bad name) and the rest of the list above. Step 9: `+i` `473`, `+k` `475`, `+l` `471` |
| ✅ | `PART` | `461`, `403`, `442`; optional reason; sent to all members incl. the one leaving; deletes the empty channel. Later: lists (`PART #a,#b`) |
| 🟡 | `QUIT` / `NICK` broadcast | `QUIT` ✅ in `removeClient()`: once to every user sharing a channel, then removed from all channels (the command itself is missing). `NICK` ⬜: once to every user sharing a channel |
| ⬜ | `KICK` | `482`, `441`, `442`; broadcast incl. kicked user |
| ⬜ | `INVITE` | `401`, `442`, `443`, `482` if `+i`; `341`; remember invite |
| ✅ | `TOPIC` | `461`, `403`, `442`; view `331`/`332`; change or clear, sent to all members; `482` if `+t` and not op (not tested until `MODE +t` exists) |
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
