#ifndef SERVER_HPP
# define SERVER_HPP

# include <string>
# include <map>
# include "Client.hpp"
# include "Message.hpp"
# include "Channel.hpp"

// our name in the prefix of every reply, e.g. ":ircserv 001 bob :Welcome..."
# define SERVER_NAME "ircserv"
# define SERVER_VERSION "1.0"

class Server {
	private:
		int			_port;
		std::string	_password;
		int			_fd;
		std::map<int, Client> _clients;
		std::map<std::string, Channel> _channels; // the server needs to remember which channels exist

		Server(const Server& other);
		Server& operator=(const Server& other);

		void acceptClient();
		void handleClientData(int fd);
		void removeClient(int fd, const std::string& reason);

		// shared helpers (Commands.cpp)
		void	sendTo(const Client& client, const std::string& line);
		void	sendNumeric(const Client& client, const std::string& code, const std::string& text);
		void	sendToChannel(const Channel& channel, const std::string& line, int exceptFd = -1);
		void	sendNames(const Client& client, const Channel& channel);
		Client*	findClientByNick(const std::string& nick);
		bool	disconnect(Client& client, const std::string& reason);

		// command handlers (Commands.cpp)
		// each returns false if the client was removed, so the caller
		// must stop using its Client& (it no longer exists)
		bool	handleCommand(Client& client, const Message& msg);
		bool	cmdCap(Client& client, const Message& msg);
		bool	cmdPass(Client& client, const Message& msg);
		bool	cmdNick(Client& client, const Message& msg);
		bool	cmdUser(Client& client, const Message& msg);
		bool	cmdPing(Client& client, const Message& msg);
		bool	cmdPrivmsg(Client& client, const Message& msg);
		bool	cmdJoin(Client& client, const Message& msg);
		bool	cmdPart(Client& client, const Message& msg);
		bool	cmdTopic(Client& client, const Message& msg);
		bool	tryRegister(Client& client);

	public:
		Server(int port, const std::string &password);
		~Server();

		void init();
		void run();
};

#endif
