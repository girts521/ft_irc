#include "Client.hpp"

#include <cstring>

// max bytes kept without a newline, so a client can't fill our memory
static const size_t MAX_INBUF = 4096;
// IRC limit: 512 bytes including "\r\n"
static const size_t MAX_LINE = 510;

Client::Client() : _fd(-1), _passOk(false), _registered(false), _discarding(false) {}

Client::Client(int fd) : _fd(fd), _passOk(false), _registered(false), _discarding(false) {}

Client::Client(const Client& other)
	: _fd(other._fd), _inBuf(other._inBuf), _nick(other._nick),
	  _username(other._username), _realname(other._realname),
	  _hostname(other._hostname), _passOk(other._passOk),
	  _registered(other._registered), _discarding(other._discarding) {}

Client& Client::operator=(const Client& other) {
	if (this != &other) {
		_fd = other._fd;
		_inBuf = other._inBuf;
		_nick = other._nick;
		_username = other._username;
		_realname = other._realname;
		_hostname = other._hostname;
		_passOk = other._passOk;
		_registered = other._registered;
		_discarding = other._discarding;
	}
	return *this;
}

Client::~Client() {}

// getters
int					Client::getFd() const { return _fd; }
const std::string&	Client::getNick() const { return _nick; }
const std::string&	Client::getUsername() const { return _username; }
const std::string&	Client::getRealname() const { return _realname; }
const std::string&	Client::getHostname() const { return _hostname; }
bool				Client::isPassOk() const { return _passOk; }
bool				Client::isRegistered() const { return _registered; }

// setters
void	Client::setNick(const std::string& nick) { _nick = nick; }
void	Client::setUsername(const std::string& username) { _username = username; }
void	Client::setRealname(const std::string& realname) { _realname = realname; }
void	Client::setHostname(const std::string& hostname) { _hostname = hostname; }
void	Client::setPassOk(bool ok) { _passOk = ok; }
void	Client::setRegistered(bool registered) { _registered = registered; }

// add raw bytes from recv() to the input buffer
// (data is not null-terminated, so use the length-based append)
void Client::appendData(const char* data, size_t n) {
	// still inside an over-long line we already dropped:
	// skip everything up to and including its '\n'
	if (_discarding) {
		const char* nl = static_cast<const char*>(std::memchr(data, '\n', n));
		if (nl == NULL)
			return;
		_discarding = false;
		size_t skip = static_cast<size_t>(nl - data) + 1;
		data += skip;
		n -= skip;
	}
	_inBuf.append(data, n);
	// no newline after MAX_INBUF bytes: drop it, and keep dropping
	// until the line ends, so its tail isn't parsed as a command
	if (_inBuf.size() > MAX_INBUF && _inBuf.find('\n') == std::string::npos) {
		_inBuf.clear();
		_discarding = true;
	}
}

// take one complete line out of the buffer (without "\r\n")
// returns false if there's no full line yet (wait for more data)
bool Client::extractLine(std::string& line) {
	std::string::size_type pos = _inBuf.find('\n');
	if (pos == std::string::npos)
		return false;

  //take the line and delete it from buffer
	line = _inBuf.substr(0, pos);
	_inBuf.erase(0, pos + 1);

	// accept both "\r\n" and a bare "\n" (nc without -C)
	if (!line.empty() && line[line.size() - 1] == '\r')
		line.erase(line.size() - 1);
  //everything over the limit is simply deleted
	if (line.size() > MAX_LINE)
		line.erase(MAX_LINE);
	return true;
}

// "nick!user@host", the prefix on every message relayed from this client
std::string Client::getPrefix() const {
	return _nick + "!" + _username + "@" + _hostname;
}
