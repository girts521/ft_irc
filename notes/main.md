# Quick notes on current main.cpp file

This should more or less explain the current main file line by line.

The socket setup (socket, setsockopt, fcntl, bind, listen) no longer lives here: it moved into `Server::init()` in `srcs/Server.cpp`. Its notes are in the section "Moved to Server::init()" at the bottom.

---

Argument parsing (lines 20–39)

The program must be run as `./ircserv <port> <password>`.

Lines 20–23: if (argc != 3)
argc counts the program name too, so two arguments means argc == 3. Otherwise print the usage to std::cerr (the stream meant for errors) and return 1 (a non-zero exit code tells the shell the program failed).

Lines 25–27: converting the port to a number
char *end;
errno = 0;
long port = std::strtol(argv[1], &end, 10);
argv[1] is text like "6667". strtol reads base-10 digits and returns the number. It also sets end to the first character it did not use, which is how bad input is detected. atoi can't do that: atoi("abc") is 0 and atoi("80x") is 80. std::stoi is C++11, and the project compiles with -std=c++98, so it isn't available.
The result is a long, not the port's final type, on purpose: you need a type wider than the valid range to notice values outside it. Stored straight into an unsigned short, 70000 would silently wrap to 4464 and pass the check.
errno is reset to 0 first because functions only set it on error and never clear it.

Line 30: validating the port
- end == argv[1]: nothing was read ("", "abc")
- *end != '\0': leftover characters after the number ("80x", "6667 ")
- errno == ERANGE: "Error: Result out of RANGE", the number didn't even fit in a long. Strictly redundant here, since port > 65535 already catches it.
- port < 1 || port > 65535: a TCP port is 16 bits, and 0 isn't usable.
The error prints the value inside quotes ('...') so empty input or trailing spaces are visible.

Lines 35–39: the password
std::string password = argv[2];
This copies the C string into a std::string, ready to pass to Server. ./ircserv 6667 "" still has argc == 3, so an empty password needs its own check.

---

Line 43: std::signal(SIGPIPE, SIG_IGN);
If you send() to a socket whose other end has already closed, the kernel sends your process SIGPIPE, and by default that kills it. Ignoring the signal means send() just returns -1 with errno = EPIPE.
Example: Alice crashes, Bob writes to #general, and the server forwards the message to Alice's dead fd. Without this line, the whole server dies and everyone is disconnected.
It stays in main (and not in Server) because it affects the whole process, not one socket.

---

Creating the server (lines 45–49)

try {
    Server server(static_cast<int>(port), password);
    server.init();
    int srv = server.getFd();
- The constructor only stores port and password, and sets _fd = -1 (no socket yet). It can't fail.
- init() does the socket setup. If a call fails, it throws, for example "bind: Address already in use".
- getFd() hands the listening fd to the loop below, because _fd is private. It's temporary: once the loop moves into Server::run() (step 3 in ROADMAP.md), getFd() and srv go away.
- static_cast<int>(port): port is a long, and the constructor takes an int. That's safe after the range check.

Lines 99–102: catch (const std::exception &e)
Any exception from init() lands here, gets printed as "Error: ...", and main returns 1. Leaving the try block destroys server, and ~Server() closes the socket, so nothing leaks (RAII).

Line 52: std::vector<int> clients;
This holds the file descriptor of every connected client. A vector is a resizable array: push_back adds, erase removes, size() counts.

---

The event loop (lines 54–98)

Building the poll list (lines 56–65)

std::vector<pollfd> pfds;
pollfd p = {srv, POLLIN, 0};
pfds.push_back(p);
A pollfd has three fields: {fd, events_you_want, revents_that_happened}. This line asks to be told when srv is readable. For a listening socket, "readable" means a new connection is waiting.

Lines 62–65 then add one pollfd per client, also watching for POLLIN (data arrived, or the client closed).

Layout to keep in mind: pfds[0] is always the server, and pfds[i + 1] matches clients[i]. The rest of the loop relies on that.

The list is rebuilt from scratch on every pass. That's simple, though slightly wasteful.

Waiting (line 67)

poll(&pfds[0], pfds.size(), -1);
This is the core of the server. The process sleeps until at least one fd has an event, and -1 means no timeout. When it returns, the kernel has filled in revents for each entry. This is how one thread handles many clients: it only touches sockets that are ready.
&pfds[0] turns the vector into a plain C array pointer, which is what poll() needs (vector elements are stored contiguously).

New connection (lines 69–77)

if (pfds[0].revents & POLLIN) {
    int c = accept(srv, NULL, NULL);
revents is a bitmask, so & POLLIN tests one bit. accept() takes a pending connection off the queue and returns a new fd used only for that client. The NULL, NULL means "I don't care about the client's address."

- if (c >= 0): accept can still fail, for example if the client gave up in the meantime. Because the socket is non-blocking, accept returns -1 instead of freezing the server.
- Line 72: the client socket is made non-blocking too. An accepted socket is a new fd and starts out blocking.
- Line 73: the fd goes into clients, so it's watched starting on the next loop pass.
- Lines 74–75: send "Hello!\r\n". IRC lines end with \r\n.

Reading from clients (lines 79–97)

for (size_t i = 0; i + 1 < pfds.size(); ++i) {
    if (pfds[i + 1].revents & POLLIN) {
This goes through every client entry (skipping index 0, the server). The condition is written i + 1 < size instead of i < size - 1 because size_t is unsigned, and size - 1 would wrap around if size were 0.

char buf[256];
ssize_t n = recv(pfds[i + 1].fd, buf, sizeof(buf) - 1, 0);
This reads up to 255 bytes, keeping one byte free for the '\0' added later. recv returns:
- > 0: the number of bytes read
- 0: the client closed the connection cleanly
- -1: an error

When n <= 0 (lines 83–91): the client is gone or broken. Its fd is closed, and the inner loop finds it in clients and erases it.

Otherwise (lines 92–95): add a null terminator so the buffer is a valid C string, then print it.

---

Moved to Server::init() (srcs/Server.cpp)

These used to be in main. They work the same way; the difference is that srv is now the member _fd, the port comes from argv instead of a hardcoded 6667, and every call is checked: on -1 it throws an error like "bind: Address already in use".

socket(AF_INET, SOCK_STREAM, 0)
This creates the listening socket and returns a file descriptor (an int, like for an open file).
- AF_INET means IPv4.
- SOCK_STREAM means TCP: a reliable byte stream.
- 0 lets the OS pick the default protocol for that pair, which is TCP.

setsockopt(... SO_REUSEADDR ...)
When you stop the server, the port can stay stuck in TIME_WAIT for about 60 seconds, and restarting fails with "Address already in use." SO_REUSEADDR lets you bind to it again right away. opt = 1 turns the option on. It does not let two running servers share a port.

fcntl(_fd, F_SETFL, O_NONBLOCK)
This makes the socket non-blocking. Normally accept() would wait until a client shows up. Non-blocking means it returns immediately (with -1 / EAGAIN if nobody is there), so the program never freezes on one call. Only poll() ever waits. (The 42 subject allows exactly this fcntl form.)

Building the address
sockaddr_in addr;
std::memset(&addr, 0, sizeof(addr));           // zero everything, including padding
addr.sin_family = AF_INET;                     // IPv4
addr.sin_addr.s_addr = htonl(INADDR_ANY);      // listen on all interfaces (0.0.0.0)
addr.sin_port = htons(_port);                  // port from argv
htonl and htons mean "host to network, long/short." Network byte order is big-endian, and your x86 CPU is little-endian, so the bytes have to be swapped. Without htons, port 6667 (0x1A0B) would end up as port 2842 (0x0B1A).

bind(...)
This attaches the socket to that address and port. The reinterpret_cast is needed because the socket API is generic C: bind takes a sockaddr*, and sockaddr_in is the IPv4-specific version of it. It fails if the port is already in use, or if it's below 1024 and you're not root.

listen(_fd, 16)
This marks the socket as passive, meaning it accepts connections. 16 is the backlog: how many finished connections can wait in the queue before you accept() them.

The destructor ~Server() closes _fd (if it's >= 0), so the socket is released however the program leaves the try block.
