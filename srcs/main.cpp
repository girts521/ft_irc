#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <string>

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
        server.run();
    } catch (const std::exception &e) {
        std::cerr << "Error: " << e.what() << '\n';
        return 1;
    }
}
