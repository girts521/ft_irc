# ft_irc roadmap

| # | Step | Status |
|---|---|---|
| 1 | Parse `<port> <password>` | ✅ done |
| 2 | `Server` class with `init()` | ✅ done |
| **3** | **Move the loop into `Server::run()`** | **← next** |
| 4 | Split the loop into `acceptClient()` / `handleClientData(fd)` / `removeClient(fd)` | |
| 5 | `Client` class (fd, nick, user, buffer, registered) + `std::map<int, Client>` | |
| 6 | Read buffering: split received data into lines on `\r\n` | |
| 7 | Registration: `PASS` → `NICK` → `USER` → reply `001` (irssi becomes "connected") | |
| 8 | Messaging: `JOIN`, `PRIVMSG`, `PART`, `QUIT` + `Channel` class | |
| 9 | Operator commands required by the subject: `KICK`, `INVITE`, `TOPIC`, `MODE` (`i t k o l`) | |

Steps 3–5 restructure the code without changing behaviour. Steps 6–9 add features. Step 7 is the first one visible in irssi.

## Effort estimate

A rough estimate of where the work on the mandatory part goes:

| Area | Steps | Share |
|---|---|---|
| Setup, socket, `poll` loop, class structure | 1–4 | ~15% |
| `Client` class + line buffering | 5–6 | ~10% |
| Registration (`PASS`/`NICK`/`USER`, error replies) | 7 | ~15% |
| Channels + `JOIN`/`PRIVMSG`/`PART`/`QUIT` | 8 | ~25% |
| `KICK`/`INVITE`/`TOPIC`/`MODE` (`i t k o l`) | 9 | ~20% |
| Edge cases, robustness, evaluation testing | — | ~15% |

Why most of the work comes after step 4:
- **Error replies:** every command needs IRC numeric error replies (for example, `NICK` needs `431`, `432` and `433`).
- **Channel state:** members, operators, topic, modes, invites, key and user limit must stay consistent through joins, parts, kicks and disconnects.
- **Partial input:** the subject tests commands sent in pieces (`nc` + Ctrl+D), so the server must buffer until it has a full line (step 6).
- **Partial output:** `send()` may not send everything at once, so each client needs an output buffer and `POLLOUT` handling (add this around step 6).

## 10-day plan (two people, mixed ownership)

Each person builds whole features end to end (parser, command and the networking they need), and the work alternates so both of you touch every layer. The goal is that either of you can explain any part of the code at evaluation.

| Day | Person A | Person B |
|---|---|---|
| 1 | **Pair:** steps 3–4, loop into `Server::run()`, split accept/read/remove. One types, the other navigates, and you swap every hour | |
| 2 | Input side: `Client` class, read buffer, split lines on `\r\n` | Output side: `sendTo()`, output buffer, `POLLOUT` |
| 3 | Message parser (`command / params / trailing`) | Registration: `PASS`/`NICK`/`USER` + `001` + numeric helpers |
| 3 | **Together:** irssi connects and gets the welcome | |
| 4 | `Channel` class + `JOIN` | `PRIVMSG` (to users, then channels) |
| 5 | `PART`, `QUIT`, cleanup on disconnect | `PING`/`PONG`, `NICK` change while connected |
| 6 | `KICK`, `INVITE` | `TOPIC` |
| 7 | `MODE` `i` `t` `k` | `MODE` `o` `l` |
| 8 | Test B's features | Test A's features |
| 9 | **Together:** full evaluation run with irssi, `nc` partial input, `valgrind` | |
| 10 | **Buffer** for bugs and surprises | |

### Rules
1. **The other person reviews every merge.** If you can't explain the other's code, ask before approving.
2. **Pair on day 1**, so you both understand the core loop everything else builds on.
3. **Agree on shared helpers early:** `sendTo()`, `findClientByNick()`, `disconnect()`, and the numeric reply helper. Stub them on day 2 so nobody waits on the other.
4. **Merge small and often**, at least once a day. You'll both touch `Server.cpp`, and small merges keep conflicts small.
5. **Swap on day 8:** each person tries to break the other's features.
6. **Skip the bonus** unless the mandatory part is finished early.

## Step 3 in detail

**`Server.hpp`**
- Add `#include <vector>` and the member `std::vector<int> _clients;`.
- Add `void run();`.
- Remove `getFd()`.

**`Server.cpp`**
- Write `void Server::run() { ... }` and move the whole `while (true)` loop into it.
- Replace `srv` with `_fd` and `clients` with `_clients`.
- Move the includes the loop needs: `<poll.h>`, `<iostream>`, `<vector>`.

**`main.cpp`**
- The `try` block shrinks to:
  ```cpp
  Server server(static_cast<int>(port), password);
  server.init();
  server.run();
  ```
- Remove the includes it no longer needs: `<poll.h>`, `<fcntl.h>`, `<sys/socket.h>`, `<netinet/in.h>`, `<vector>`, `<cstring>`, `<unistd.h>`.

**To consider:** client fds are never closed when the server exits, because `~Server()` only closes `_fd`. Add a loop that closes every fd in `_clients` as well.

**Test:** behaviour is unchanged. irssi connects and gets `Hello!`, and the server prints what irssi sends.

## Testing with irssi

```
./ircserv 6667 pw          # terminal 1
irssi                      # terminal 2
/connect localhost 6667 pw
```

- `/quote <RAW LINE>` sends any raw IRC line, even before the server has sent `001`.
- `/rawlog open ~/irssi.log` logs every line in both directions (`<<` received, `>>` sent).
- `nc -C localhost 6667` is a raw client: you type IRC lines yourself, and `-C` sends `\r\n` line endings.
