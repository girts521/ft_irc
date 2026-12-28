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

void Server::sendToChannel(const Channel& channel, const std::string& line, int exceptFd) {
	const std::set<int>&members = channel.getMembers();

	for (std::set<int>::const_iterator it = members.begin(); it != members.end(); it++) {
		if (*it == exceptFd)
			continue;
		std::map<int, Client>::iterator found = _clients.find(*it);
		if (found != _clients.end())
			sendTo(found->second, line);
	}
}

bool Server::handleCommand(Client& client, const Message& msg) {
	const std::string& cmd = msg.command;

	if (cmd == "CAP")	return cmdCap(client, msg);
	if (cmd == "NICK")	return cmdNick(client, msg);
	if (cmd == "USER")	return cmdUser(client, msg);
	if (cmd == "PING")	return cmdPing(client, msg);
	if (cmd == "PRIVMSG")	return cmdPrivmsg(client, msg);
	if (cmd == "JOIN")	return cmdJoin(client, msg);
	if (cmd == "PART")	return cmdPart(client, msg);
	if (cmd == "TOPIC")	return cmdTopic(client, msg);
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
	std::string line = ":" + client.getPrefix() + " JOIN " + name;
	sendToChannel(_channels[name], line);

	// show the topic, only to the client who just joined
	if (!_channels[name].getTopic().empty())
		sendNumeric(client, "332", name + " :" + _channels[name].getTopic());
	return true;
}

// registered? param given?
// find the channel, 403 if missing
// is the client a member? 442 if not
// tell everyone in the channel
// remove the client
// channel empty? delete it
bool Server::cmdPart(Client& client, const Message& msg) {
	if (!client.isRegistered())
		return true;
	if (msg.params.empty()) {
		sendNumeric(client, "461", "PART :Not enough parameters");
		return true;
	}
	const std::string& name = msg.params[0];
	std::map<std::string, Channel>::iterator it = _channels.find(name);
	if (it == _channels.end()) {
		sendNumeric(client, "403", name + " :No such channel");
		return true;
	}
	if (!it->second.hasMember(client.getFd())) {
		sendNumeric(client, "442", name + " :You're not on that channel");
		return true;
	}
	std::string line = ":" + client.getPrefix() + " PART " + name;
	if (msg.params.size() > 1)
		line += " :" + msg.params[1];
	sendToChannel(it->second, line);

	it->second.removeMember(client.getFd());
	if (it->second.hasNoMembers())
		_channels.erase(it);
	return true;
}

// TOPIC #42        -> show the topic (only to this client)
// TOPIC #42 :hello -> change it, and tell everyone in the channel
// TOPIC #42 :      -> clear it, and tell everyone in the channel
// If the channel is +t, only operators can change or clear it.
bool Server::cmdTopic(Client& client, const Message& msg) {
	if (!client.isRegistered())
		return true;
	if (msg.params.empty()) {
		sendNumeric(client, "461", "TOPIC :Not enough parameters");
		return true;
	}
	const std::string& name = msg.params[0];
	std::map<std::string, Channel>::iterator it = _channels.find(name);
	if (it == _channels.end()) {
		sendNumeric(client, "403", name + " :No such channel");
		return true;
	}
	if (!it->second.hasMember(client.getFd())) {
		sendNumeric(client, "442", name + " :You're not on that channel");
		return true;
	}

	Channel& channel = it->second;
	if (msg.params.size() == 1) {
		if (channel.getTopic().empty())
			sendNumeric(client, "331", name + " :No topic is set");
		else
			sendNumeric(client, "332", name + " :" + channel.getTopic());
		return true;
	}

	if (channel.isTopicRestricted() && !channel.isOperator(client.getFd())) {
		sendNumeric(client, "482", name + " :You're not channel operator");
		return true;
	}
	channel.setTopic(msg.params[1]);
	std::string line = ":" + client.getPrefix() + " TOPIC " + name + " :" + msg.params[1];
	sendToChannel(channel, line);
	return true;
}