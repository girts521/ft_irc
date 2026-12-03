#include <csignal>
#include <cstring>
#include <iostream>
#include <vector>

#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

//The server opens a non-blocking TCP socket on port 6667 and uses poll() inside an infinite loop
//to watch for incoming connections and readable client sockets. When a client connects, 
//accept() creates a dedicated non-blocking client socket, adds it to clients, and sends "Hello!\r\n".
//On each loop tick, poll() wakes up when data arrives or a client disconnects,
//and recv() either prints the received bytes or closes and removes the client socket.
int main() {
    std::signal(SIGPIPE, SIG_IGN);

    //this sets up the socket for AF_INET = ipv4, SOCK_STREAM = TCP, 0 = use default protocol for this pair (ipv4+SOCK_STREAM)
    int srv = socket(AF_INET, SOCK_STREAM, 0);

    int opt = 1;
    //adds the SO_REUSEADDR option to the srv socket,
    //which lets to reconnect to the same socket/port
    //prevents: "Address already in use"
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    
    //just makes the socket non-blocking, so accept() returns -1 if no one is knocking.
    //allows the endless loop of accept() and new clients without freezing
    fcntl(srv, F_SETFL, O_NONBLOCK);

    sockaddr_in addr;
    std::memset(&addr, 0, sizeof(addr));
    //addr setup...sets the ipv4, listen on all interfaces and on port 6667
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(6667);

    //attaches the socket to the port and address.
    bind(srv, reinterpret_cast<sockaddr *>(&addr), sizeof(addr));
    //creates a passive listening socket. 16 is number of connections in queue
    listen(srv, 16);

    //array of clients
    std::vector<int> clients;

    while (true) {
        std::vector<pollfd> pfds;
        pollfd p = {srv, POLLIN, 0};
        pfds.push_back(p);

        for (size_t i = 0; i < clients.size(); ++i) {
            pollfd cp = {clients[i], POLLIN, 0};
            pfds.push_back(cp);
        }

        poll(&pfds[0], pfds.size(), -1);

        if (pfds[0].revents & POLLIN) {
            int c = accept(srv, NULL, NULL);
            if (c >= 0) {
                fcntl(c, F_SETFL, O_NONBLOCK);
                clients.push_back(c);
                const char *hi = "Hello!\r\n";
                send(c, hi, std::strlen(hi), 0);
            }
        }

        for (size_t i = 0; i + 1 < pfds.size(); ++i) {
            if (pfds[i + 1].revents & POLLIN) {
                char buf[256];
                ssize_t n = recv(pfds[i + 1].fd, buf, sizeof(buf) - 1, 0);
                if (n <= 0) {
                    int fd = pfds[i + 1].fd;
                    close(fd);
                    for (size_t j = 0; j < clients.size(); ++j) {
                        if (clients[j] == fd) {
                            clients.erase(clients.begin() + j);
                            break;
                        }
                    }
                } else {
                    buf[n] = '\0';
                    std::cout << "got: " << buf;
                }
            }
        }
    }
}
