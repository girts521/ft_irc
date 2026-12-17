#ifndef MESSAGE_HPP
# define MESSAGE_HPP

# include <string>
# include <vector>

// one parsed IRC line: [":prefix "] COMMAND [params...] [" :trailing"]
// the trailing part (after " :") is stored as the last param
struct Message {
	std::string					prefix;		// without the ':' (clients rarely send one)
	std::string					command;	// uppercased, e.g. "NICK"
	std::vector<std::string>	params;
};

// returns false for a line with no command (only spaces, or only a prefix)
bool	parseMessage(const std::string& line, Message& msg);

#endif
