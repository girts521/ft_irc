#include "Server.hpp"

#include <sys/socket.h>

#include <cctype>
#include <iostream>

// TODO::
// QUIT - clean disconnect
// JOIN and Channel - implement channels, this should be bigger
// PART - leave a channel
// Improve PRIVMSG to send to all channels
// TOPIC - view or set a topic in the channel
// KICK, INVITE - operator only commands
// MODE i t k o - different modes...
//

void Server::sendTo(const Client& client, const std::string& line) {
	std::string out = line + "\r\n";
	std::cout << ">> " << client.getFd() << ": " << line << std::endl;
	send(client.getFd(), out.data(), out.size(), 0);
}

void Server::sendNumeric(const Client& client, const std::string& code, const std::string& text) {
	std::string target = client.getNick().empty() ? "*" : client.getNick();
	sendTo(client, std::string(":") + SERVER_NAME + " " + code + " " + target + " " + text);
}

// Send ERROR and close the connection. Returns false so handlers can
// `return disconnect(...)`: the client is gone afterwards.
bool Server::disconnect(Client& client, const std::string& reason) {
	sendTo(client, "ERROR :Closing Link: " + client.getHostname() + " (" + reason + ")");
	removeClient(client.getFd());
	return false;
}

// IRC nicks are case-insensitive (RFC 2812 2.2): "Girts" == "girts"
static std::string lowerNick(const std::string& nick) {
	std::string out = nick;
	for (size_t i = 0; i < out.size(); ++i)
		out[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(out[i])));
	return out;
}

// Any client holding this nick, registered or not, or NULL.
Client* Server::findClientByNick(const std::string& nick) {
	std::string wanted = lowerNick(nick);
	for (std::map<int, Client>::iterator it = _clients.begin(); it != _clients.end(); ++it) {
		if (!it->second.getNick().empty() && lowerNick(it->second.getNick()) == wanted)
			return &it->second;
	}
	return NULL;
}

bool Server::handleCommand(Client& client, const Message& msg) {
	const std::string& cmd = msg.command;

	// only the registration commands work before 001 (add QUIT here once it exists)
	if (!client.isRegistered() && cmd != "CAP" && cmd != "PASS" && cmd != "NICK"
		&& cmd != "USER" && cmd != "PING" && cmd != "PONG") {
		sendNumeric(client, "451", ":You have not registered");
		return true;
	}

	if (cmd == "CAP")	return cmdCap(client, msg);
	if (cmd == "PASS")	return cmdPass(client, msg);
	if (cmd == "NICK")	return cmdNick(client, msg);
	if (cmd == "USER")	return cmdUser(client, msg);
	if (cmd == "PING")	return cmdPing(client, msg);
	if (cmd == "PRIVMSG")	return cmdPrivmsg(client, msg);
	// ignored for now: PONG (answer to our PING)
	if (cmd == "PONG")	return true;

	sendNumeric(client, "421", cmd + " :Unknown command");
	return true;
}

// CAP LS: irssi asks which extra features we support, and waits for the
// answer before it sends NICK/USER. We support none: reply with an empty list.
bool Server::cmdCap(Client& client, const Message& msg) {
	if (!msg.params.empty() && msg.params[0] == "LS")
		sendTo(client, std::string(":") + SERVER_NAME + " CAP * LS :");
	return true;
}

// PASS must come before NICK/USER (RFC 2812 3.1.1).
// A wrong password disconnects right away.
bool Server::cmdPass(Client& client, const Message& msg) {
	if (client.isRegistered()) {
		sendNumeric(client, "462", ":You may not reregister");
		return true;
	}
	if (msg.params.empty()) {
		sendNumeric(client, "461", "PASS :Not enough parameters");
		return true;
	}
	if (msg.params[0] == _password) {
		client.setPassOk(true);
		return true;
	}
	sendNumeric(client, "464", ":Password incorrect");
	return disconnect(client, "Password incorrect");
}

bool Server::cmdNick(Client& client, const Message& msg) {
	if (msg.params.empty()) {
		sendNumeric(client, "431", ":No nickname given");
		return true;
	}
	// nick changes after registering are not supported yet
	if (client.isRegistered())
		return true;
	Client* owner = findClientByNick(msg.params[0]);
	if (owner && owner != &client) {
		sendNumeric(client, "433", msg.params[0] + " :Nickname is already in use");
		return true;
	}
	client.setNick(msg.params[0]);
	return tryRegister(client);
}

bool Server::cmdUser(Client& client, const Message& msg) {
	if (client.isRegistered()) {
		sendNumeric(client, "462", ":You may not reregister");
		return true;
	}
	if (msg.params.size() < 4) {
		sendNumeric(client, "461", "USER :Not enough parameters");
		return true;
	}
	client.setUsername(msg.params[0]);
	client.setRealname(msg.params[3]);
	return tryRegister(client);
}

bool Server::tryRegister(Client& client) {
	if (client.isRegistered() || client.getNick().empty() || client.getUsername().empty())
		return true;
	if (!client.isPassOk()) {
		sendNumeric(client, "464", ":Password incorrect");
		return disconnect(client, "Password incorrect");
	}

	client.setRegistered(true);
	// 001 is what makes irssi count itself as connected
	sendNumeric(client, "001", ":Welcome to the Internet Relay Network " + client.getPrefix());
	sendNumeric(client, "002", std::string(":Your host is ") + SERVER_NAME + ", running version " + SERVER_VERSION);
	sendNumeric(client, "003", ":This server was created for ft_irc");
	sendNumeric(client, "004", std::string(SERVER_NAME) + " " + SERVER_VERSION + " o itkol");
	sendNumeric(client, "422", ":MOTD File is missing");
	std::cout << "client " << client.getFd() << " registered as " << client.getNick() << std::endl;
	return true;
}

bool Server::cmdPing(Client& client, const Message& msg) {
	if (msg.params.empty()) {
		sendNumeric(client, "409", ":No origin specified");
		return true;
	}
	sendTo(client, std::string(":") + SERVER_NAME + " PONG " + SERVER_NAME + " :" + msg.params[0]);
	return true;
}

bool Server::cmdPrivmsg(Client& client, const Message& msg) {
	// unregistered clients already got 451 in handleCommand
	if (msg.params.empty()) {
		sendNumeric(client, "411", ":No recipient given (PRIVMSG)");
		return true;
	}
	if (msg.params.size() < 2 || msg.params[1].empty()) {
		sendNumeric(client, "412", ":No text to send");
		return true;
	}
	// half-registered clients can't receive messages yet
	Client* target = findClientByNick(msg.params[0]);
	if (!target || !target->isRegistered()) {
		sendNumeric(client, "401", msg.params[0] + " :No such nick/channel");
		return true;
	}
	sendTo(*target, ":" + client.getPrefix() + " PRIVMSG " + msg.params[0] + " :" + msg.params[1]);
	return true;
}
