#ifndef SERVER_HPP
# define SERVER_HPP

# include <string>
# include <map>
# include "Client.hpp"
# include "Message.hpp"

class Server {
	private:
		int			_port;
		std::string	_password;
		int			_fd;
		std::map<int, Client> _clients;

		Server(const Server& other);
		Server& operator=(const Server& other);

		void acceptClient();
		void handleClientData(int fd);
		void removeClient(int fd);

	public:
		Server(int port, const std::string &password);
		~Server();

		void init();
		void run();
};

#endif
