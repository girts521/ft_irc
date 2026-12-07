#include <csignal>
#include <cstring>
#include <iostream>
#include <vector>

#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cstdlib>
#include <cerrno>
#include <string>
#include <exception>

#include "Server.hpp"

int main(int argc, char **argv) {
    if (argc != 3) {
        std::cerr << "Usage: " << argv[0] << " <port> <password>" << '\n';
        return 1;
    }

    char *end;
    errno = 0;
    long port = std::strtol(argv[1], &end, 10);
    
    // ERANGE stands for "Error: Result out of RANGE"
    if (end == argv[1] || *end != '\0' || errno == ERANGE || port < 1 || port > 65535) {
        std::cerr << "Error: Invalid port '" << argv[1] << "'" << '\n';
        return 1;
    }

    std::string password = argv[2];
    if (password.empty()) {
        std::cerr << "Error: password must not be empty" << '\n';
        return 1;
    }

    // ignore SIGPIPE: send() to a disconnected client returns -1 instead of killing the server
    // e.g. Alice crashes, Bob writes to #general, server forwards it to Alice's dead fd
    std::signal(SIGPIPE, SIG_IGN);

    try {
        // Creates the server object.
        Server server(static_cast<int>(port), password);
        server.init();
        int srv = server.getFd();

        // clients holds the fd of every connected client
        std::vector<int> clients;

        while (true) {
            // start building the list of fds that poll() should watch
            std::vector<pollfd> pfds;
            // {which fd to watch?, is there something to read?, the result - starts at 0}
            pollfd p = {srv, POLLIN, 0};
            // adds it to the list.
            pfds.push_back(p);

            // loop adds every client to the poll() list.
            for (size_t i = 0; i < clients.size(); ++i) {
                pollfd cp = {clients[i], POLLIN, 0};
                pfds.push_back(cp);
            }

            // Server waits. The program sleeps here until at least one socket needs attentio
            // -1 wait forever
            poll(&pfds[0], pfds.size(), -1);

            // POLLIN - client is waiting to be accepted
            if (pfds[0].revents & POLLIN) {
                // takes the first connection off that queue
                // and creates a new socket for it.
                // It returns that socket's fd, stored in c.
                int c = accept(srv, NULL, NULL);
                if (c >= 0) {
                    // makes the new client's socket non-blocking
                    fcntl(c, F_SETFL, O_NONBLOCK);
                    clients.push_back(c);
                    // test: log new connections
                    std::cout << "client " << c << " connected" << std::endl;
                    const char *hi = "Hello!\r\n";
                    send(c, hi, std::strlen(hi), 0);
                }
            }

            // reads from every client that has something to say,
            for (size_t i = 0; i + 1 < pfds.size(); ++i) {
                if (pfds[i + 1].revents & POLLIN) {
                    char buf[512];
                    // This line reads the bytes a client sent into buf
                    // and stores how many it got in n.
                    ssize_t n = recv(pfds[i + 1].fd, buf, sizeof(buf) - 1, 0);

                    // or removes the ones that have left
                    if (n <= 0) {
                        int fd = pfds[i + 1].fd;
                        close(fd);
                        // test: log disconnections
                        std::cout << "client " << fd << " disconnected" << std::endl;
                        for (size_t j = 0; j < clients.size(); ++j) {
                            if (clients[j] == fd) {
                                clients.erase(clients.begin() + j);
                                break;
                            }
                        }
                    } else {
                        // the line that finishes the string
                        buf[n] = '\0';
                        std::cout << "got: " << buf;
                    }
                }
            }
        }
    } catch (const std::exception &e) {
        std::cerr << "Error: " << e.what() << '\n';
        return 1;
    }
}
