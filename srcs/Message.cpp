#include "Message.hpp"

#include <cctype>

// IRC allows at most 15 params; anything after that belongs to the last one
static const size_t MAX_PARAMS = 15;

// skip spaces starting at pos, return the first non-space position
static std::string::size_type skipSpaces(const std::string& s, std::string::size_type pos) {
	while (pos < s.size() && s[pos] == ' ')
		++pos;
	return pos;
}

// cut the next space-separated word out of s, starting at pos
static std::string nextWord(const std::string& s, std::string::size_type& pos) {
	std::string::size_type end = s.find(' ', pos);
	if (end == std::string::npos)
		end = s.size();
	std::string word = s.substr(pos, end - pos);
	pos = end;
	return word;
}

// examples:
//   "NICK bob"                    -> NICK [bob]
//   "USER b 0 * :Bob Smith"       -> USER [b, 0, *, Bob Smith]
//   "privmsg #a :hi :) there"     -> PRIVMSG [#a, hi :) there]
//   ":bob!b@h PRIVMSG #a :hi"     -> prefix "bob!b@h", PRIVMSG [#a, hi]
bool parseMessage(const std::string& line, Message& msg) {
	msg.prefix.clear();
	msg.command.clear();
	msg.params.clear();

	std::string::size_type pos = skipSpaces(line, 0);

	// optional prefix: ":nick!user@host "
	if (pos < line.size() && line[pos] == ':') {
		++pos;
		msg.prefix = nextWord(line, pos);
		pos = skipSpaces(line, pos);
	}

	if (pos >= line.size())
		return false;
	msg.command = nextWord(line, pos);
	// commands are case-insensitive: "nick" == "NICK"
	for (std::string::size_type i = 0; i < msg.command.size(); ++i)
		msg.command[i] = static_cast<char>(std::toupper(static_cast<unsigned char>(msg.command[i])));

	while (true) {
		pos = skipSpaces(line, pos);
		if (pos >= line.size())
			break;
		// ":" starts the trailing param: the rest of the line, spaces included
		// (it may be empty, e.g. "TOPIC #a :" clears the topic)
		if (line[pos] == ':' || msg.params.size() == MAX_PARAMS - 1) {
			if (line[pos] == ':')
				++pos;
			msg.params.push_back(line.substr(pos));
			break;
		}
		msg.params.push_back(nextWord(line, pos));
	}
	return true;
}
