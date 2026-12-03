# Quick notes on current main.cpp file

This should more or less explain the current main file line by line. 

---

Setup (lines 18–32)

Line 18: std::signal(SIGPIPE, SIG_IGN);
If you send() to a socket whose other end has already closed, the kernel sends your process SIGPIPE, and by default that kills it. Ignoring the signal means send() just returns -1 with errno = EPIPE. Every server needs this, or one client disconnecting at the wrong moment can take the whole server down.

Line 20: int srv = socket(AF_INET, SOCK_STREAM, 0);
This creates the listening socket and returns a file descriptor (an int, like for an open file).
- AF_INET means IPv4.
- SOCK_STREAM means TCP: a reliable byte stream.
- 0 lets the OS pick the default protocol for that pair, which is TCP.

Lines 21–22: setsockopt(... SO_REUSEADDR ...)
When you stop the server, the port can stay stuck in TIME_WAIT for a while, and restarting fails with "Address already in use." SO_REUSEADDR lets you bind to it again right away. opt = 1 turns the option on.

Line 23: fcntl(srv, F_SETFL, O_NONBLOCK);
This makes the socket non-blocking. Normally accept() would wait until a client shows up. Non-blocking means it returns immediately (with -1 / EAGAIN if nobody is there), so the program never freezes on one call. (The 42 subject allows exactly this fcntl form, so this is fine.)

Lines 25–29: building the address
sockaddr_in addr;
std::memset(&addr, 0, sizeof(addr));           // zero everything, including padding
addr.sin_family = AF_INET;                     // IPv4
addr.sin_addr.s_addr = htonl(INADDR_ANY);      // listen on all interfaces (0.0.0.0)
addr.sin_port = htons(6667);                   // port 6667, the classic IRC port
htonl and htons mean "host to network, long/short." Network byte order is big-endian, and your x86 CPU is little-endian, so the bytes have to be swapped. Without htons, port 6667 would end up as some other port.

Line 31: bind(...)
This attaches the socket to that address and port. The reinterpret_cast is needed because the socket API is generic C: bind takes a sockaddr*, and sockaddr_in is the IPv4-specific version of it.

Line 32: listen(srv, 16);
This marks the socket as passive, meaning it accepts connections. 16 is the backlog: how many finished connections can wait in the queue before you accept() them.

Line 34: std::vector<int> clients;
This holds the file descriptor of every connected client.

---

The event loop (lines 36–77)

Building the poll list (lines 37–44)

std::vector<pollfd> pfds;
pollfd p = {srv, POLLIN, 0};
pfds.push_back(p);
A pollfd has three fields: {fd, events_you_want, revents_that_happened}. This line asks to be told when srv is readable. For a listening socket, "readable" means a new connection is waiting.

Lines 41–44 then add one pollfd per client, also watching for POLLIN (data arrived, or the client closed).

Layout to keep in mind: pfds[0] is always the server, and pfds[i + 1] matches clients[i]. The rest of the loop relies on that.

The list is rebuilt from scratch on every pass. That's simple, though slightly wasteful.

Waiting (line 46)

poll(&pfds[0], pfds.size(), -1);
This is the core of the server. The process sleeps until at least one fd has an event, and -1 means no timeout. When it returns, the kernel has filled in revents for each entry. This is how one thread handles many clients: it only touches sockets that are ready.

New connection (lines 48–56)

if (pfds[0].revents & POLLIN) {
    int c = accept(srv, NULL, NULL);
revents is a bitmask, so & POLLIN tests one bit. accept() takes a pending connection off the queue and returns a new fd used only for that client. The NULL, NULL means "I don't care about the client's address."

- if (c >= 0): accept can still fail, for example if the client gave up in the meantime.
- Line 51: the client socket is made non-blocking too.
- Line 52: the fd goes into clients, so it's watched starting on the next loop pass.
- Lines 53–54: send "Hello!\r\n". IRC lines end with \r\n.

Reading from clients (lines 58–76)

for (size_t i = 0; i + 1 < pfds.size(); ++i) {
    if (pfds[i + 1].revents & POLLIN) {
This goes through every client entry (skipping index 0, the server). The condition is written i + 1 < size instead of i < size - 1 because size_t is unsigned, and size - 1 would wrap around if size were 0.

char buf[256];
ssize_t n = recv(pfds[i + 1].fd, buf, sizeof(buf) - 1, 0);
This reads up to 255 bytes, keeping one byte free for the '\0' added later. recv returns:
- > 0: the number of bytes read
- 0: the client closed the connection cleanly
- -1: an error

When n <= 0 (lines 62–70): the client is gone or broken. Its fd is closed, and the inner loop finds it in clients and erases it.

Otherwise (lines 71–74): add a null terminator so the buffer is a valid C string, then print it.
