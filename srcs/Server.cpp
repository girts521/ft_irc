#include "Server.hpp"

#include <cerrno>
#include <cstring>
#include <stdexcept>

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <poll.h>

#include <iostream>
#include <utility>
#include <vector>

static void throwSysError(const std::string &what) {
	throw std::runtime_error(what + ": " + std::strerror(errno));
}

Server::Server(int port, const std::string& password) : _port(port), _password(password), _fd(-1) {}

Server::~Server() {
	// close every client still connected, then the listening socket
	for (std::map<int, Client>::iterator it = _clients.begin(); it != _clients.end(); ++it)
		close(it->first);
	if (_fd >= 0)
		close(_fd);
}

// called by run() when a new client is waiting to connect
void Server::acceptClient() {
	// new socket for the client, -1 if it already left
	// addr gets the client's IP, used as its hostname in "nick!user@host"
	sockaddr_in addr;
	socklen_t len = sizeof(addr);
	int c = accept(_fd, reinterpret_cast<sockaddr *>(&addr), &len);
	if (c >= 0) {
		// non-blocking, so recv()/send() never freeze the server
		fcntl(c, F_SETFL, O_NONBLOCK);
		// store the client by its fd (Client(c) because ctor is explicit)
		Client client(c);
		client.setHostname(inet_ntoa(addr.sin_addr));
		_clients.insert(std::make_pair(c, client));
		// test: log new connections
		std::cout << "client " << c << " connected from " << client.getHostname() << std::endl;
	}
}

void Server::handleClientData(int fd) {
	char buf[512];
	// reads the bytes the client sent into buf, n = how many
	ssize_t n = recv(fd, buf, sizeof(buf), 0);

	// 0 = client closed the connection, -1 = error
	if (n <= 0) {
		removeClient(fd);
		return;
	}

	std::map<int, Client>::iterator it = _clients.find(fd);
	if (it == _clients.end())
		return;
	Client& client = it->second;

	// buffer the bytes, then handle every complete line we have so far
	// (one recv can hold half a command, or several)
	client.appendData(buf, static_cast<size_t>(n));
	std::string line;
	Message msg;
	while (client.extractLine(line)) {
		// test: log each line received
		std::cout << "<< " << fd << ": " << line << std::endl;
		// empty lines are silently ignored
		if (!parseMessage(line, msg))
			continue;
		// test: show the parsed command; later: handleCommand(client, msg)
		std::cout << "   command " << msg.command << ", " << msg.params.size() << " params" << std::endl;
	}
}

void Server::removeClient(int fd) {
	close(fd);
	// test: log disconnections
	std::cout << "client " << fd << " disconnected" << std::endl;
	_clients.erase(fd);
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

// main loop: wait with poll(), then handle whichever sockets are ready
void Server::run() {
	while (true) {
		// list of fds poll() should watch: server first, then every client
		std::vector<pollfd> pfds;
		// {which fd to watch?, is there something to read?, the result - starts at 0}
		pollfd p = {_fd, POLLIN, 0};
		pfds.push_back(p);

		// it->first is the client's fd (the map key)
		for (std::map<int, Client>::iterator it = _clients.begin(); it != _clients.end(); ++it) {
			pollfd cp = {it->first, POLLIN, 0};
			pfds.push_back(cp);
		}

		// sleeps until at least one socket needs attention (-1 = wait forever)
		if (poll(&pfds[0], pfds.size(), -1) < 0) {
			// interrupted by a signal: just poll again
			if (errno == EINTR)
				continue;
			throwSysError("poll");
		}

    //0 is the listening socket - thus pollin is new connections here
		// POLLIN on the server socket: a client is waiting to be accepted
		if (pfds[0].revents & POLLIN)
			acceptClient();

    //but here its on i which is a client fd, so it means that some cient i sent bytes.
    //thats a new message or a disconnect
		for (size_t i = 1; i < pfds.size(); ++i) {
			if (pfds[i].revents & POLLIN) {
				handleClientData(pfds[i].fd);
			}
		}
	}
}
