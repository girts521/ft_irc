# Channels: progress

### 1. `Channel` class skeleton
[Channel.hpp](../includes/Channel.hpp), [Channel.cpp](../srcs/Channel.cpp)

- New class holding one channel's data: `_name`, `_topic`, `_members`, `_operators` (sets of fds), plus `_invited`, `_invitedOnly` and `_topicRestricted` for step 9.
- Orthodox Canonical Form: default constructor, `Channel(name)`, copy constructor, `operator=` and destructor. Every mode starts off.
- `Channel.cpp` added to the Makefile.

### 2. Channel member and operator functions
[Channel.cpp](../srcs/Channel.cpp)

- `getName`, `getTopic`, `setTopic`.
- Members: `addMember` (also uses up a pending invite), `removeMember` (also takes away operator rights), `hasMember`, `hasNoMembers`, `getMemberCount`, `getMembers`.
- Operators: `addOperator` (only works for someone who is already a member), `removeOperator`, `isOperator`.

### 3. Channel storage in the server
[Server.hpp](../includes/Server.hpp)

- Added `#include "Channel.hpp"`.
- Added `std::map<std::string, Channel> _channels;`, so the server remembers which channels exist, keyed by name.

### 4. `cmdJoin` written
[Commands.cpp](../srcs/Commands.cpp)

- An unregistered client, or a JOIN with no channel name, is ignored.
- A channel that doesn't exist is created, and the client joins as its operator.
- In a channel that already exists, the client joins as a normal member.
- The JOIN line is sent back to the client, so irssi opens the channel window.
- Declared in [Server.hpp](../includes/Server.hpp) next to the other `cmd*` functions.

### 5. JOIN connected to the switchboard
[Commands.cpp](../srcs/Commands.cpp)

- `if (cmd == "JOIN") return cmdJoin(client, msg);` in `handleCommand`. Before this, JOIN got `421 Unknown command`.

**Tested:** `JOIN #42` returns `:alice!alice@127.0.0.1 JOIN #42`.

---

## Still to do

In build order. Each step ends with something that can be tested in nc or irssi. Details are in [step8-channels-plan.md](step8-channels-plan.md).

### Step 8: channels

| # | What | Why |
|---|---|---|
| 1 | **Helpers:** `toLower`, `isValidChannelName`, `findChannel`, `findClientByNick`, `broadcast`, `sendNames`, `splitComma` | Every channel command uses them. `broadcast` sends one line to all members of a channel. |
| 2 | **JOIN, complete:** send the JOIN line to all members, `332` topic, `353`/`366` member list, skip clients who are already members, lowercase names, errors `461` and `476` | Other members see who joins, and irssi shows the nick list. |
| 3 | **MODE `#chan`** → `324`, **MODE `#chan b`** → `368`, **WHO** → `315` | irssi sends these by itself after a join. Without them, it prints `Unknown command` errors. |
| 4 | **PRIVMSG to a channel**, errors `401` `403` `404` `411` `412` | Members can chat in the channel. The sender gets no copy (irssi would show it twice). |
| 5 | **PART**, delete the channel when it's empty | irssi closes the window only when it receives the PART line back. |
| 6 | **QUIT** + `removeFromAllChannels`, also on lost connection in `removeClient` | Without this, a disconnected client stays in its channels, and later messages go to a dead or reused fd. |
| 7 | **NAMES**, **TOPIC** (read and set) | `/names` and `/topic` in irssi. |
| 8 | **NICK change** after registration, broadcast to shared channels, error `433` | Other members see `alice is now known as alice2`. |
| 9 | **Comma lists** (`JOIN #a,#b`, `PART #a,#b`), **NOTICE** | irssi uses comma lists when it rejoins channels after a reconnect. |

### Step 9: operator commands and modes

| What | Why |
|---|---|
| **`Channel`:** add `_key` (`+k`) and `_limit` (`+l`), getters and setters for `+i`, `+t`, the invite list, `isFull()`, `getModeString()` | Data for MODE and the JOIN checks. `_limit` must start at `0` in every constructor. |
| **JOIN checks:** `473` (`+i`), `475` (`+k`), `471` (`+l`) | Invite-only channels, channel passwords, member limits. |
| **TOPIC check:** `482` when `+t` is set and the client is not an operator | Only operators change the topic on `+t` channels. |
| **KICK** | Operator removes a member from the channel. |
| **INVITE** | Operator invites a client to a `+i` channel. |
| **MODE `i t k o l`**, full version | Operators change the channel modes. The subject requires all five. |
| **Clear stale invites** on disconnect (`removeInvite` on every channel) | A new client can get the same fd and inherit an old invite. |
