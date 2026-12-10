#ifndef CLIENT_HPP
# define CLIENT_HPP

# include <cstddef>
# include <string>

class Client {
	private:
		int			_fd;
		std::string	_inBuf;
		std::string	_nick;
		std::string	_username;
		std::string	_realname;
		std::string	_hostname;
		bool		_passOk;
		bool		_registered;
		bool		_discarding;	// dropping an over-long line until its '\n'

	public:
		Client();
		explicit Client(int fd);
		Client(const Client& other);
		Client& operator=(const Client& other);
		~Client();

		// getters
		int					getFd() const;
		const std::string&	getNick() const;
		const std::string&	getUsername() const;
		const std::string&	getRealname() const;
		const std::string&	getHostname() const;
		bool				isPassOk() const;
		bool				isRegistered() const;

		// setters
		void				setNick(const std::string& nick);
		void				setUsername(const std::string& username);
		void				setRealname(const std::string& realname);
		void				setHostname(const std::string& hostname);
		void				setPassOk(bool ok);
		void				setRegistered(bool registered);

		// buffering (step 6)
		void				appendData(const char* data, size_t n);
		bool				extractLine(std::string& line);

		// "nick!user@host", the prefix on every message relayed from this client
		std::string			getPrefix() const;
};

#endif
