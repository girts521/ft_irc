#include "Server.hpp"

#include <cerrno>
#include <cstring>
#include <stdexcept>

#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

static void throwSysError(const std::string &what) {
	throw std::runtime_error(what + ": " + std::strerror(errno));
}

Server::Server(int port, const std::string& password) : _port(port), _password(password), _fd(-1) {}

Server::~Server() {
	if (_fd >= 0)
		close(_fd);
}

void Server::init() {
	// ask the kernel for a new IPv4 TCP socket
	_fd = socket(AF_INET, SOCK_STREAM, 0);
	if (_fd < 0)
		throwSysError("socket");

	// allow quick restarts: rebind the port even while old
	// connections are still in TIME_WAIT (~60s after shutdown)
	// after Ctrl+C to stop the server, and you restart it straight away.
	int opt = 1;
	if (setsockopt(_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0)
		throwSysError("setsockopt");

	// make the socket non-blocking: accept() returns -1/EAGAIN
	// instead of waiting, so only poll() ever blocks
	// e.g. client leaves before accept(): blocking accept() would freeze the server
	if (fcntl(_fd, F_SETFL, O_NONBLOCK) < 0)
		throwSysError("fcntl");

	// IPv4 address + port the server will listen on
	sockaddr_in addr;
	// Sets every byte to 0 (struct starts with garbage + padding)
	std::memset(&addr, 0, sizeof(addr));
	// IPv4, must match AF_INET from socket()
	addr.sin_family = AF_INET;
	// listen on all interfaces (0.0.0.0), htonl = host to network byte order
	addr.sin_addr.s_addr = htonl(INADDR_ANY);
	// port from argv, htons = host to network order (big-endian)
	addr.sin_port = htons(static_cast<unsigned short>(_port));

	// attach the socket to that IP:port (fails if port is already in use)
	if (bind(_fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) < 0)
		throwSysError("bind");

	// accept incoming connections, kernel queues up to 16 until accept()
	if (listen(_fd, 16) < 0)
		throwSysError("listen");
}

int Server::getFd() const {
	return _fd;
}
