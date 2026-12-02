#ifndef IRCSERV_HPP
# define IRCSERV_HPP

# include <iostream>
# include <string>

class Server
{
	private:
		int			_port;
		std::string	_password;

		Server(const Server &other);
		Server &operator=(const Server &other);

	public:
		Server(int port, const std::string &password);
		~Server();

		void	run(void);
};

#endif
