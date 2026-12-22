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
	sendTo(client, "ERROR :Closing Link: " + client.getHostname() + " (Password incorrect)");
	removeClient(client.getFd());
	return false;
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
	// NICK + USER without a correct PASS: reject, otherwise PASS could be skipped
	if (!client.isPassOk()) {
		sendNumeric(client, "464", ":Password incorrect");
		sendTo(client, "ERROR :Closing Link: " + client.getHostname() + " (Password incorrect)");
		removeClient(client.getFd());
		return false;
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
