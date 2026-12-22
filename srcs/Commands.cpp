#include "Server.hpp"

#include <sys/socket.h>

#include <iostream>

// TODO::
// QUIT - clean disconnect
// JOIN and Channel - implement channels, this should be bigger
// PART - leave a channel
// Improve PRIVMSG to send to all channels
// TOPIC - view or set a topic in the channel
// KICK, INVITE - operator only commands
// MODE i t k o - different modes...
// PASS - the password check
// A proper user lookup function that is more robust and separate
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

bool Server::handleCommand(Client& client, const Message& msg) {
	const std::string& cmd = msg.command;

	if (cmd == "CAP")	return cmdCap(client, msg);
	if (cmd == "NICK")	return cmdNick(client, msg);
	if (cmd == "USER")	return cmdUser(client, msg);
	if (cmd == "PING")	return cmdPing(client, msg);
	if (cmd == "PRIVMSG")	return cmdPrivmsg(client, msg);
	if (cmd == "JOIN")	return cmdJoin(client, msg);
	// ignored for now: PASS (no password check yet), PONG (answer to our PING)
	if (cmd == "PASS" || cmd == "PONG")	return true;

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

bool Server::cmdNick(Client& client, const Message& msg) {
	if (msg.params.empty() || client.isRegistered())
		return true;
	client.setNick(msg.params[0]);
	return tryRegister(client);
}

bool Server::cmdUser(Client& client, const Message& msg) {
	if (msg.params.size() < 4 || client.isRegistered())
		return true;
	client.setUsername(msg.params[0]);
	client.setRealname(msg.params[3]);
	return tryRegister(client);
}

bool Server::tryRegister(Client& client) {
	if (client.isRegistered() || client.getNick().empty() || client.getUsername().empty())
		return true;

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
	if (msg.params.empty())
		return true;
	sendTo(client, std::string(":") + SERVER_NAME + " PONG " + SERVER_NAME + " :" + msg.params[0]);
	return true;
}

bool Server::cmdPrivmsg(Client& client, const Message& msg) {
  //if the client is not registered or we dont have params[1]
	if (!client.isRegistered() || msg.params.size() < 2)
		return true;
  //finds the client  TODO:should be a proper separate func
	for (std::map<int, Client>::iterator it = _clients.begin(); it != _clients.end(); ++it) {
		if (it->second.getNick() == msg.params[0])
			sendTo(it->second, ":" + client.getPrefix() + " PRIVMSG " + msg.params[0] + " :" + msg.params[1]);
	}
	return true;
}

// JOIN #42: the client enters a channel.
// If the channel does not exist yet, it is created and the client
// becomes its operator (the first one in is in charge).
bool Server::cmdJoin(Client& client, const Message& msg) {
	// not registered yet, or no channel name given: ignore
	// return true = the client still exists
	if(!client.isRegistered() || msg.params.empty())
		return true;

	const std::string& name = msg.params[0];
	if(_channels.find(name) == _channels.end()) {
		_channels[name] = Channel(name);
		_channels[name].addMember(client.getFd());
		_channels[name].addOperator(client.getFd());
	} else {
		// channel already exists: just add the client as a normal member
		_channels[name].addMember(client.getFd());
	}
	// send the JOIN line back to the client
	// irssi only opens the channel window when it gets this line
	sendTo(client, ":" + client.getPrefix() + " JOIN " + name);
	return true;
}
