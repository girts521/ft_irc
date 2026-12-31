# Commands and reply codes

What each command does, and every code the server sends. What is already built is in [ROADMAP.md](ROADMAP.md), or run `python3 tests/test_all.py`.

There are two kinds of lines from the server:

```
:alice!alice@127.0.0.1 JOIN #42              something a client did (starts with the client's prefix)
:ircserv 403 alice #42 :No such channel      a reply from the server (code, then your nick, or * if you have none yet)
```

`[ ]` = optional. "All members" includes the client who sent the command.

---

## 1. Commands

### Connecting

| Command | What it does | Who gets a line | Codes |
|---|---|---|---|
| `CAP LS` | irssi asks which extras we support: none | the client: `CAP * LS :` | - |
| [`PASS <password>`](https://modern.ircdocs.horse/#pass-message) | checks the password, must come before `NICK` / `USER` | - | `461` `462` `464` |
| [`NICK <nick>`](https://modern.ircdocs.horse/#nick-message) | sets the nick, or changes it later | on a change: the client and everyone who shares a channel, once each | `431` `432` `433` |
| [`USER <user> 0 * :<real name>`](https://modern.ircdocs.horse/#user-message) | sets the username and real name | - | `461` `462` |
| [`PING <text>`](https://modern.ircdocs.horse/#ping-message) | checks the connection | the client: `PONG ircserv :<text>` | `409` |
| [`QUIT [:<reason>]`](https://modern.ircdocs.horse/#quit-message) | leaves the server | everyone who shares a channel, once each | - |

After a correct `PASS`, `NICK` and `USER`, the client gets the welcome: `001` `002` `003` `004` `422`.

A wrong or missing password gives `464`, then `ERROR :Closing Link: ...`, and the connection is closed.

### Channels and messages

| Command | What it does | Who gets a line | Codes |
|---|---|---|---|
| [`JOIN <#chan> [<key>]`](https://modern.ircdocs.horse/#join-message) | enters a channel. The first one in creates it and is operator | all members | replies: `332` (if there is a topic) `353` `366`<br>errors: `461` `476` `471` `473` `475` |
| [`PART <#chan> [:<reason>]`](https://modern.ircdocs.horse/#part-message) | leaves a channel. An empty channel is deleted | all members | `461` `403` `442` |
| [`PRIVMSG <nick> :<text>`](https://modern.ircdocs.horse/#privmsg-message) | message to one client | that client | `411` `412` `401` |
| [`PRIVMSG <#chan> :<text>`](https://modern.ircdocs.horse/#privmsg-message) | message to a channel | all members **except** the sender | `411` `412` `403` `404` |
| [`NOTICE <target> :<text>`](https://modern.ircdocs.horse/#notice-message) | like `PRIVMSG` | like `PRIVMSG` | never sends an error |
| [`NAMES <#chan>`](https://modern.ircdocs.horse/#names-message) | shows the member list | only the client | `353` `366` |
| [`WHO <#chan>`](https://modern.ircdocs.horse/#who-message) | irssi sends it after a join. We answer with an empty list | only the client | `315` |
| [`TOPIC <#chan>`](https://modern.ircdocs.horse/#topic-message) | shows the topic | only the client | replies: `331` `332`<br>errors: `461` `403` `442` |
| [`TOPIC <#chan> :<text>`](https://modern.ircdocs.horse/#topic-message) | changes the topic. Empty text clears it | all members | `461` `403` `442` `482` (if `+t`) |

### Operators

| Command | What it does | Who gets a line | Codes |
|---|---|---|---|
| [`KICK <#chan> <nick> [:<reason>]`](https://modern.ircdocs.horse/#kick-message) | removes a member | all members, the kicked one too | `461` `403` `442` `482` `441` |
| [`INVITE <nick> <#chan>`](https://modern.ircdocs.horse/#invite-message) | invites a client. Only operators can if the channel is `+i` | the invited client | reply: `341`<br>errors: `461` `401` `403` `442` `443` `482` |
| [`MODE <#chan>`](https://modern.ircdocs.horse/#mode-message) | shows the modes. Not only for operators | only the client | reply: `324`<br>error: `403` |
| [`MODE <#chan> b`](https://modern.ircdocs.horse/#mode-message) | irssi asks for the ban list. We have none | only the client | `368` |
| [`MODE <#chan> <+/-mode> [<param>]`](https://modern.ircdocs.horse/#mode-message) | changes a mode | all members | `461` `403` `442` `482` `441` `472` |

The five modes ([reference](https://modern.ircdocs.horse/#channel-modes)):

| Mode | Param | What it does | Error it causes |
|---|---|---|---|
| `i` | none | only invited clients can join | `473` on `JOIN` |
| `t` | none | only operators can change the topic | `482` on `TOPIC` |
| `k` | the key | joining needs the key | `475` on `JOIN` |
| `o` | a nick | gives or takes operator rights | `441` if the nick is not in the channel |
| `l` | a number (only for `+l`) | maximum number of members | `471` on `JOIN` |

### For every command

- Unknown command: `421`.
- Sent before registering: `451`, except `CAP`, `PASS`, `NICK`, `USER`, `PING`, `PONG` and `QUIT`.

---

## 2. Codes

The last column is what you give to `sendNumeric()` as text. It adds `:ircserv <code> <your nick>` in front.

### Replies (not errors)

| Code | Meaning | Text |
|---|---|---|
| `001` | welcome. irssi counts as connected after this | `:Welcome to the Internet Relay Network alice!alice@127.0.0.1` |
| `002` | server name and version | `:Your host is ircserv, running version 1.0` |
| `003` | when the server was created | `:This server was created for ft_irc` |
| `004` | server name, version and supported modes | `ircserv 1.0 o itkol` |
| `315` | end of the `WHO` list | `#42 :End of WHO list` |
| `324` | modes of a channel | `#42 +it` |
| `331` | the channel has no topic | `#42 :No topic is set` |
| `332` | the topic | `#42 :hello all` |
| `341` | your invite was sent. RFC 2812 has `#42 bob`, but real servers send this order | `bob #42` |
| `353` | member list, `@` before operators | `= #42 :@alice bob` |
| `366` | end of the member list | `#42 :End of /NAMES list.` |
| `368` | end of the ban list | `#42 :End of channel ban list` |
| `422` | no message of the day. Part of our welcome | `:MOTD File is missing` |

### Errors

| Code | Meaning | Text |
|---|---|---|
| `401` | no client with this nick | `bob :No such nick/channel` |
| `403` | the channel does not exist | `#42 :No such channel` |
| `404` | you can't write to a channel you are not in | `#42 :Cannot send to channel` |
| `409` | `PING` without text | `:No origin specified` |
| `411` | message without a target | `:No recipient given (PRIVMSG)` |
| `412` | message without text | `:No text to send` |
| `421` | the command does not exist | `BLABLA :Unknown command` |
| `431` | `NICK` without a nick | `:No nickname given` |
| `432` | the nick has characters that are not allowed | `1abc :Erroneous nickname` |
| `433` | someone else has this nick | `alice :Nickname is already in use` |
| `441` | the target is not in the channel | `bob #42 :They aren't on that channel` |
| `442` | you are not in the channel | `#42 :You're not on that channel` |
| `443` | the invited client is already in the channel | `bob #42 :is already on channel` |
| `451` | you must register first | `:You have not registered` |
| `461` | a parameter is missing | `JOIN :Not enough parameters` |
| `462` | you are already registered | `:You may not reregister` |
| `464` | wrong or missing password | `:Password incorrect` |
| `471` | the channel is full (`+l`) | `#42 :Cannot join channel (+l)` |
| `472` | this mode does not exist | `x :is unknown mode char to me for #42` |
| `473` | you need an invite (`+i`) | `#42 :Cannot join channel (+i)` |
| `475` | wrong or missing key (`+k`) | `#42 :Cannot join channel (+k)` |
| `476` | bad channel name | `42 :Bad Channel Mask` |
| `482` | only operators can do this | `#42 :You're not channel operator` |

---

## 3. References

The commands in part 1 link to their section in Modern IRC.

| Source | Use it for |
|---|---|
| [Modern IRC](https://modern.ircdocs.horse/) | how commands behave on today's servers and clients. **Look here first** |
| [Modern IRC: numerics](https://modern.ircdocs.horse/#numerics) | what each code means |
| [Table of all codes](https://defs.ircdocs.horse/defs/numerics) | the format of one code, and where servers differ |
| [RFC 2812](https://www.rfc-editor.org/rfc/rfc2812) | the official client protocol: [connecting (3.1)](https://www.rfc-editor.org/rfc/rfc2812#section-3.1), [channels (3.2)](https://www.rfc-editor.org/rfc/rfc2812#section-3.2), [messages (3.3)](https://www.rfc-editor.org/rfc/rfc2812#section-3.3), [codes with exact texts (5)](https://www.rfc-editor.org/rfc/rfc2812#section-5) |
| [RFC 1459](https://www.rfc-editor.org/rfc/rfc1459) | the original from 1993, updated by RFC 2812. Only for background |

If they disagree, follow Modern IRC. The subject decides **what** to build, these pages show **how** a line should look.
