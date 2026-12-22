# Step 8: channels — how they work and how to build them

This file has two parts:

1. **How IRC channels work**, in plain words, with the exact lines that go over the wire.
2. **The build plan**: the `Channel` class, what changes in `Server`, the handlers, the order to build them in, and how to test each piece.

Operator commands (`KICK`, `INVITE`, `TOPIC` with `+t`, `MODE i t k o l`) are step 9. This plan adds the fields they need now, so step 9 only adds commands and does not change the design.

Based on the 17 Dec code: `Commands.cpp` has `CAP`, `NICK`, `USER`, `PING`, `PRIVMSG` to a nick. Replies are sent with `sendTo()` directly (the step 6 output queue is not in yet).

---

## Part 1: how channels work

### What a channel is

A channel is a named chat room, for example `#42`. It is just a **list of clients** plus a few settings. When one member sends a message to the channel, the server copies that message to **every other member**. That copying is called **broadcasting**.

A channel has:

| Thing | Meaning |
|---|---|
| name | starts with `#`, for example `#42`. Names are case-insensitive: `#42Berlin` and `#42berlin` are the same channel. |
| members | the clients that are in it right now |
| operators | members with extra rights (kick, invite, change topic or modes). Shown with `@` before the nick. |
| topic | a line of text that describes the channel. Can be empty. |
| modes | settings: `i` invite-only, `t` only operators change the topic, `k` password (key), `l` user limit. (Step 9.) |

Important rules:

- **A channel is created when the first person joins it.** There is no "create channel" command.
- **The first person to join becomes operator.**
- **A channel is deleted when the last person leaves.** (Through `PART`, `QUIT`, a kick, or a lost connection.)
- A client can be in many channels at the same time.
- Only members can send to a channel (we choose this; it is the normal `+n` behaviour of real servers).

### The prefix: who sent this

Every message the server relays from a client starts with that client's prefix:

```
:alice!alice@localhost PRIVMSG #42 :hello
 ^^^^^^^^^^^^^^^^^^^^^
 nick ! username @ host        (Client::getPrefix() already builds this)
```

Replies made by the server itself start with the server name instead: `:ircserv 353 ...`.

### JOIN — entering a channel

The client sends:

```
JOIN #42
```

The server answers, **in this order**:

```
:alice!alice@localhost JOIN #42                     → to everyone in #42, INCLUDING alice
:ircserv 332 alice #42 :Welcome to 42                → to alice, only if the topic is set
:ircserv 353 alice = #42 :@bob carol alice           → to alice: the member list (NAMES)
:ircserv 366 alice #42 :End of /NAMES list.          → to alice: end of the member list
```

What each line does:

- **The `JOIN` echo** is the important one. The server sends alice her own JOIN back. **irssi only opens the channel window when it receives this line.** Without it, irssi thinks the join failed. The other members get the same line, and that is how they see "alice has joined #42".
- **`332`** gives the topic. If there is no topic, send nothing (real servers do not send `331` on join).
- **`353`** lists the members, separated by spaces. Operators get `@` in front. The `=` means "public channel". If the list is very long, real servers split it over several `353` lines; we can send one line.
- **`366`** says "the list is finished". irssi waits for it before it shows the nick list.

Right after a join, **irssi sends two more commands by itself**:

```
MODE #42
WHO #42
```

and sometimes `MODE #42 b` (ban list). If the server answers `421 Unknown command`, irssi still works but prints errors in the window. So we answer them simply (see "Small replies irssi expects" below).

JOIN can also take several channels and keys separated by commas: `JOIN #a,#b keyA,keyB`. Split on `,` and treat each channel one by one. `JOIN 0` means "leave all channels"; it is optional, you can skip it.

If the client is already in the channel, do nothing.

### PRIVMSG to a channel

```
client sends:      PRIVMSG #42 :hello everyone
others receive:    :alice!alice@localhost PRIVMSG #42 :hello everyone
```

- Sent to **every member except the sender**. (The sender's client shows its own message already. If you echo it back, irssi shows it twice.)
- If the target starts with `#`, it is a channel. Otherwise it is a nick, as now.
- The message text is always sent with `:` in front, because it can contain spaces.

`NOTICE` works exactly like `PRIVMSG` but the server must **never** send an error reply to a `NOTICE`. It is easy to add with the same code and a flag.

### PART — leaving a channel

```
client sends:      PART #42 :bye
everyone in #42:   :alice!alice@localhost PART #42 :bye      (alice too)
```

- Send the PART line to **all members including the one leaving** (irssi closes the window when it gets it), then remove the client.
- If the channel is now empty, delete it.
- The reason is optional. `PART #a,#b` leaves several channels.

### NAMES — the member list

```
client sends:      NAMES #42
server replies:    :ircserv 353 alice = #42 :@bob carol alice
                   :ircserv 366 alice #42 :End of /NAMES list.
```

This is the same code as the end of JOIN, so write it once as a helper and use it in both places. If the channel does not exist, send only the `366`.

### TOPIC — reading and setting the topic

```
TOPIC #42                       → read
  :ircserv 332 alice #42 :Welcome to 42        (topic is set)
  :ircserv 331 alice #42 :No topic is set      (topic is empty)

TOPIC #42 :New topic here       → set
  :alice!alice@localhost TOPIC #42 :New topic here     → to all members, alice too

TOPIC #42 :                     → clear the topic (empty text)
```

In step 8, any member can set the topic. In step 9, when the channel has mode `+t`, only operators can (else `482`). Leave a comment where that check will go.

How to tell "read" from "clear": read is `params.size() == 1`; set or clear is `params.size() >= 2` (the parser already puts the trailing text as the last param, and an empty trailing gives an empty string).

### QUIT and lost connections

```
client sends:             QUIT :gone home
everyone sharing a channel with alice:
                          :alice!alice@localhost QUIT :gone home
```

- The QUIT line goes to every client that shares **at least one** channel with alice, **once** each (bob can be with alice in three channels; he must get one QUIT line, not three).
- Then remove alice from every channel, delete channels that became empty, and close the connection.
- **The same cleanup must happen when the connection simply drops** (recv returns 0, Ctrl+C in nc). Use a reason like `:Client exited` or `:Connection closed`. Otherwise the channel keeps a member that no longer exists, and the next broadcast writes to a closed or reused fd.
- QUIT has no channel parameter, so it does not use any channel error replies.
- Before closing, real servers send `ERROR :Closing Link: ...` to the quitting client. Nice to have, not required.

### NICK change while in channels

```
client sends:             NICK alice2
alice and everyone sharing a channel with her:
                          :alice!alice@localhost NICK :alice2
```

- Build the prefix **before** changing the nick (the line must show the old name).
- Send it once to each client that shares a channel, **and once to alice herself** (irssi needs it to update its own name).
- Right now `cmdNick` ignores NICK after registration. Step 8 is where that changes. Since nicks now matter to others, `433 Nickname is already in use` must also be checked.

### Error replies for step 8

Every numeric has the form `:ircserv <code> <your nick> <params> :<text>`; `sendNumeric()` already adds the first part.

| Code | Name | When | Example text after the nick |
|---|---|---|---|
| 401 | ERR_NOSUCHNICK | PRIVMSG to a nick that does not exist | `bob :No such nick/channel` |
| 403 | ERR_NOSUCHCHANNEL | PART/TOPIC/PRIVMSG to a channel that does not exist | `#42 :No such channel` |
| 404 | ERR_CANNOTSENDTOCHAN | PRIVMSG to a channel you are not in | `#42 :Cannot send to channel` |
| 411 | ERR_NORECIPIENT | `PRIVMSG` with no target | `:No recipient given (PRIVMSG)` |
| 412 | ERR_NOTEXTTOSEND | `PRIVMSG #42` with no text | `:No text to send` |
| 442 | ERR_NOTONCHANNEL | PART/TOPIC on a channel you are not in | `#42 :You're not on that channel` |
| 451 | ERR_NOTREGISTERED | any channel command before registration | `:You have not registered` |
| 461 | ERR_NEEDMOREPARAMS | `JOIN` or `PART` with no channel | `JOIN :Not enough parameters` |
| 476 | ERR_BADCHANMASK | JOIN with a name that does not start with `#` | `42 :Bad Channel Mask` |

And the normal replies: `331`, `332`, `353`, `366` (above).

JOIN errors for step 9 (the checks go in JOIN, the data comes from MODE/INVITE): `471` channel full (`+l`), `473` invite only (`+i`), `475` bad key (`+k`).

### Small replies irssi expects

These keep irssi's window clean. They are tiny:

| irssi sends | Answer |
|---|---|
| `MODE #42` | `:ircserv 324 alice #42 +` (in step 9, the real modes, for example `+tk`) |
| `MODE #42 b` | `:ircserv 368 alice #42 :End of channel ban list` |
| `MODE alice +i` (user mode, after 001) | ignore, or do nothing |
| `WHO #42` | `:ircserv 315 alice #42 :End of WHO list` (an empty list is fine) |

A full `WHO` (`352` lines) is optional.

### Valid channel names

- Starts with `#`.
- At least 2 characters, at most 50.
- No space, no comma, no `^G` (byte 7). (Spaces cannot reach us anyway because the parser splits on them.)
- Compare names in lowercase. Store the map key in lowercase, but keep the name as the first person typed it for display.

---

## Part 2: the build plan

### Design in one picture

```
Server
 ├─ _clients  : std::map<int, Client>          (key = fd)        already there
 └─ _channels : std::map<std::string, Channel> (key = lowercase name)   NEW

Channel
 ├─ name, topic
 ├─ members   : std::set<int>   (fds)
 ├─ operators : std::set<int>   (fds, always a subset of members)
 ├─ invited   : std::set<int>   (fds)          step 9
 └─ modes     : inviteOnly, topicRestricted, key, limit     step 9
```

Why store **fds** and not `Client*` or nicks:

- The fd is already the key of `_clients`, so going from a member to its `Client` is `_clients.find(fd)`.
- A nick can change; an fd stays the same for the whole connection. Storing nicks would mean updating every channel on NICK.
- Pointers into a `std::map` stay valid in C++98, but fds are simpler to print and debug, and there is no risk of a dangling pointer after `erase`.

The one rule this creates: **when a client is removed, it must be removed from every channel first.** One function does that (see `removeFromAllChannels` below).

`Channel` only holds data. It does **not** send anything, because sending is the job of `Server` (`sendTo`, and later the output queue from step 6). This keeps `Channel` simple and means step 6 only changes `sendTo`.

### `includes/Channel.hpp`

```cpp
#ifndef CHANNEL_HPP
# define CHANNEL_HPP

# include <string>
# include <set>
# include <cstddef>

class Channel {
	private:
		std::string		_name;		// as first typed, for display
		std::string		_topic;
		std::set<int>	_members;	// fds
		std::set<int>	_operators;	// fds, subset of _members

		// step 9 (default: all off)
		std::set<int>	_invited;
		bool			_inviteOnly;	// +i
		bool			_topicRestricted;	// +t
		std::string		_key;			// +k, empty = no key
		size_t			_limit;			// +l, 0 = no limit

	public:
		Channel();
		explicit Channel(const std::string& name);
		Channel(const Channel& other);
		Channel& operator=(const Channel& other);
		~Channel();

		const std::string&		getName() const;
		const std::string&		getTopic() const;
		void					setTopic(const std::string& topic);

		// members
		void					addMember(int fd);
		void					removeMember(int fd);	// also removes from _operators and _invited
		bool					hasMember(int fd) const;
		bool					isEmpty() const;
		size_t					size() const;
		const std::set<int>&	getMembers() const;

		// operators
		void					addOperator(int fd);
		void					removeOperator(int fd);
		bool					isOperator(int fd) const;

		// step 9: add getters/setters for the mode fields and invited list here
};

#endif
```

`Channel()` (default constructor) is needed because `std::map::operator[]` uses it. In C++98, `std::map` also needs the copy constructor and `operator=`; the defaults would work, but the 42 Orthodox Canonical Form wants them written.

A useful extra: `std::string getModeString() const` returning for example `"+tk"`. Step 8 returns `"+"`; step 9 fills it in. It is used by the `324` reply.

### Changes to `Server.hpp`

```cpp
# include <set>
# include "Channel.hpp"

	private:
		std::map<std::string, Channel>	_channels;

		// helpers (Commands.cpp or a new Channels.cpp)
		Client*		findClientByNick(const std::string& nick);
		Channel*	findChannel(const std::string& name);	// NULL if none
		void		broadcast(const Channel& chan, const std::string& line, int exceptFd);
		void		sendNames(const Client& client, const Channel& chan);	// 353 + 366
		void		removeFromAllChannels(Client& client, const std::string& quitLine);
		static std::string	toLower(const std::string& s);
		static bool	isValidChannelName(const std::string& name);
		static std::vector<std::string>	splitComma(const std::string& s);

		// handlers
		bool	cmdJoin(Client& client, const Message& msg);
		bool	cmdPart(Client& client, const Message& msg);
		bool	cmdNames(Client& client, const Message& msg);
		bool	cmdTopic(Client& client, const Message& msg);
		bool	cmdQuit(Client& client, const Message& msg);
		bool	cmdMode(Client& client, const Message& msg);	// step 8: view only
		bool	cmdWho(Client& client, const Message& msg);		// step 8: just 315
```

Putting the channel handlers in a new `srcs/Channels.cpp` keeps `Commands.cpp` small and makes merges easier. Add it to the Makefile.

### What each helper does

**`broadcast(chan, line, exceptFd)`**
For each fd in `chan.getMembers()`: skip `exceptFd`, find the client in `_clients`, `sendTo` it. Pass `-1` as `exceptFd` to send to everyone (JOIN, PART, TOPIC). Pass the sender's fd for PRIVMSG.

**`sendNames(client, chan)`**
Build `"@bob carol alice"`: for each member fd, add `"@"` if operator, then the nick, with spaces between. Then send `353` and `366`.

**`removeFromAllChannels(client, quitLine)`**
Used by QUIT and by `removeClient()`:
1. Make a `std::set<int> notify`.
2. For each channel the client is in: add all other members to `notify`, then `removeMember(fd)`.
3. Delete channels that are now empty. **Careful with erase while looping a map** in C++98: `_channels.erase(it++);` (not `it = erase(it)`, which is C++11).
4. If `quitLine` is not empty, `sendTo` each fd in `notify` once.

The same "collect into a `std::set<int>` and send once" idea is used for the NICK broadcast.

**`removeClient(fd)`** (already in `Server.cpp`) changes to:
```
find the client
removeFromAllChannels(client, ":" + prefix + " QUIT :<reason>")   (only if registered)
close(fd)
_clients.erase(fd)
```
Give it a reason parameter, for example `removeClient(int fd, const std::string& reason)`, so a QUIT reason and "Connection closed" both work.

When the step 6 `_closing` flag arrives, the order becomes: broadcast and remove from channels right away, then close after the output buffer is flushed. The channel part does not change.

### Handlers, in short

**`cmdJoin`**
```
if not registered → 451
if no params → 461
names = splitComma(params[0]); keys = splitComma(params[1]) if present
for each name (index i):
    if !isValidChannelName(name) → 476, continue
    key = toLower(name)
    if channel does not exist:
        _channels[key] = Channel(name); chan.addMember(fd); chan.addOperator(fd)
    else:
        if already member → continue
        // step 9 checks go here: +i and not invited → 473, +k and wrong key → 475, +l full → 471
        chan.addMember(fd)
        // step 9: remove fd from invited
    broadcast(chan, ":" + prefix + " JOIN " + chan.getName(), -1)
    if topic not empty → 332
    sendNames(client, chan)
```

**`cmdPrivmsg`** (extend the existing one)
```
if not registered → 451
if no params → 411; if 1 param or empty text → 412
for each target in splitComma(params[0]):     (optional, irssi sends one target)
    if target starts with '#':
        chan = findChannel(target); if none → 403
        if !chan->hasMember(fd) → 404
        broadcast(*chan, ":" + prefix + " PRIVMSG " + chan->getName() + " :" + text, fd)
    else:
        c = findClientByNick(target); if none → 401
        sendTo(*c, ...)  as now
```

**`cmdPart`**
```
451 / 461 checks
for each name in splitComma(params[0]):
    chan = findChannel(name); if none → 403
    if not member → 442
    line = ":" + prefix + " PART " + chan->getName()  (+ " :" + reason if given)
    broadcast(*chan, line, -1)     // before removing, so the leaver gets it too
    chan->removeMember(fd)
    if chan->isEmpty() → _channels.erase(toLower(name))
```

**`cmdNames`**: no params → may list nothing and send `366 * :End of /NAMES list.`; with a channel → `sendNames` or only `366`.

**`cmdTopic`**: 451 / 461; channel missing → 403; not member → 442; 1 param → 331 or 332; 2 params → (step 9: if `+t` and not operator → 482) set topic, broadcast `TOPIC` line to all.

**`cmdQuit`**: reason = params[0] or `"Client Quit"`; `removeClient(fd, "Quit: " + reason)`; `return false` (the client is gone, the existing return-value rule already handles this).

**`cmdNick`** (change): after registration, check `433` (and `431` no nick given, `432` bad characters if step 7 has not done it), build the NICK line with the **old** prefix, set the new nick, send to self + everyone sharing a channel (once each).

**`cmdMode`** (step 8 version): if target starts with `#`: channel missing → 403; `params.size() == 1` → `324 nick #chan +`; `params[1] == "b"` → `368`; anything else → ignore for now (step 9). Target is a nick → ignore.

**`cmdWho`**: send `315 nick <mask> :End of WHO list`.

### Order to build it in

Each step ends with something you can see working. Do not move on until the test passes.

| # | Build | Test (see below) |
|---|---|---|
| 1 | `Channel` class (data only), add to Makefile, `_channels` in `Server`. Helpers: `toLower`, `isValidChannelName`, `findChannel`, `findClientByNick`, `broadcast`. | Builds with `-Wall -Wextra -Werror -std=c++98`. |
| 2 | `JOIN` for **one** channel: create, first = operator, echo JOIN, `332`, `353`/`366` via `sendNames`. | nc: join, see the 3 lines. irssi: `/join #42` opens a window with `@you` in the nick list. |
| 3 | `MODE #chan` → `324`, `MODE #chan b` → `368`, `WHO` → `315`. | irssi window shows no `Unknown command` errors after join. |
| 4 | `PRIVMSG #chan` + errors `401 403 404 411 412`. Move the nick lookup into `findClientByNick`. | Two irssi clients chat in `#42`. nc not in channel gets `404`. |
| 5 | `PART` + delete empty channel. | Leave and rejoin; after everyone leaves, the next joiner is operator again (proves the channel was deleted). |
| 6 | `removeFromAllChannels` + `QUIT` + cleanup in `removeClient` on lost connection. | Ctrl+C one nc in a channel: others see a QUIT line, server does not crash, the next message to the channel works. |
| 7 | `NAMES`, `TOPIC` (read and set, no `+t` check yet). | `/names`, `/topic #42 hello`, a new joiner sees `332`. |
| 8 | `NICK` change broadcast + `433`. | Change nick in irssi; the other client sees `alice is now known as alice2`. |
| 9 | Comma lists (`JOIN #a,#b`, `PART #a,#b`), `NOTICE`, `JOIN 0` (optional). | nc tests below. |

Steps 2–5 are the minimum for "two irssi users chat in `#42`". Steps 6 and 8 are the ones that keep the channel data correct; most crashes at evaluation come from a member that was not cleaned up.

### How to test

**Start the server and two raw clients:**
```
./ircserv 6667 pw              # terminal 1
nc -C localhost 6667           # terminal 2  (-C sends \r\n; without it, plain \n is fine too)
nc -C localhost 6667           # terminal 3
```

In each nc, register first:
```
PASS pw
NICK alice            (bob in the other one)
USER alice 0 * :Alice
```

**JOIN (step 2):**
```
alice> JOIN #42
       :alice!alice@localhost JOIN #42
       :ircserv 353 alice = #42 :@alice
       :ircserv 366 alice #42 :End of /NAMES list.
bob>   JOIN #42
bob gets:   :bob!bob@localhost JOIN #42
            :ircserv 353 bob = #42 :@alice bob
            :ircserv 366 bob #42 :End of /NAMES list.
alice gets: :bob!bob@localhost JOIN #42
```

**PRIVMSG (step 4):**
```
alice> PRIVMSG #42 :hi bob
bob gets:   :alice!alice@localhost PRIVMSG #42 :hi bob
alice gets: nothing
```
A third nc that did not join: `PRIVMSG #42 :hi` → `404`. `PRIVMSG #nope :hi` → `403`.

**PART and empty channel (step 5):**
```
alice> PART #42 :bye      → both get :alice!alice@localhost PART #42 :bye
bob>   PART #42           → channel is now empty and deleted
bob>   JOIN #42           → 353 shows @bob  (bob is operator: it is a new channel)
```

**Lost connection (step 6):** both in `#42`, press Ctrl+C in alice's nc. Bob gets `:alice!alice@localhost QUIT :...`. Then bob sends `PRIVMSG #42 :still here` → no crash, nothing is sent to the old fd. Run the server under `valgrind` for this test at least once.

**Partial input still works with channels** (subject test):
```
nc localhost 6667
JO<Ctrl+D>IN #4<Ctrl+D>2<Enter>
```

**irssi:**
```
/connect -notls localhost 6667 pw
/join #42
/msg #42 hello        (or just type in the channel window)
/names
/topic #42 Welcome to 42
/part #42
/nick alice2
/quit
```
Open a second irssi (with `irssi --home=/tmp/irssi2` so it uses another config) to have two users. Watch the server's `<<` and `>>` log lines while doing this: they show exactly what irssi sends and what the server answers.

### Leaving room for step 9

Already in this design, so step 9 does not need to change it:

- `Channel` has `_operators`, `_invited`, `_inviteOnly`, `_topicRestricted`, `_key`, `_limit`. All default to "off", so step 8 code behaves like a plain open channel.
- `JOIN` has a marked place for the `471`/`473`/`475` checks and for removing a used invite.
- `TOPIC` has a marked place for the `482` check when `+t` is set.
- `cmdMode` exists and already answers `MODE #chan` with `324`; step 9 fills in the mode string and adds `+/-i t k o l`.
- `sendNames` already puts `@` before operators, so `MODE +o` changes show up in `/names` with no extra work.
- `findClientByNick` is needed by `KICK`, `INVITE` and `MODE +o`.
- `removeMember` also removes the fd from `_operators` and `_invited`, so a kick or quit never leaves stale operator rights behind.

One choice for step 9 to make: what happens when the last operator leaves but members remain. The simple and allowed answer is "nothing": the channel has no operator until it is recreated. Real servers do the same.

### Things that are easy to get wrong

- Forgetting to send the JOIN echo to the joiner → irssi never opens the window.
- Echoing PRIVMSG back to the sender → irssi shows every message twice.
- Removing the client **before** broadcasting PART → the leaver never gets the PART line and irssi keeps the window open.
- Lost connection without channel cleanup → later broadcasts use a closed fd (or a new client that got the same fd number).
- Sending QUIT/NICK several times to someone who shares several channels → use a `std::set<int>`.
- Building the NICK line after changing the nick → the line shows the new nick twice.
- Erasing from `_channels` inside a loop with `it = erase(it)` → that is C++11; use `erase(it++)`.
- Case: `JOIN #A` then `PRIVMSG #a` must reach the same channel → always look up with `toLower`.
