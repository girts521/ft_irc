#include "Channel.hpp"

Channel::Channel() : _name(),
					 _topic(),
					 _members(),
					 _operators(),
					 _invited(),
					 _invitedOnly(false),
					 _topicRestricted(false)
{}

Channel::Channel(const std::string& name) : _name(name),
											_topic(),
											_members(),
											_operators(),
											_invited(),
											_invitedOnly(false),
											_topicRestricted(false)
{}

Channel::Channel(const Channel& other) : _name(other._name),
										 _topic(other._topic),
										 _members(other._members),
										 _operators(other._operators),
										 _invited(other._invited),
										 _invitedOnly(other._invitedOnly),
										 _topicRestricted(other._topicRestricted)
{}

Channel& Channel::operator=(const Channel& other) {
	if (this != &other) {
		_name = other._name;
		_topic = other._topic;
		_members = other._members;
		_operators = other._operators;
		_invited = other._invited;
		_invitedOnly = other._invitedOnly;
		_topicRestricted = other._topicRestricted;
	}
	return *this;
}

Channel::~Channel() {}

const std::string& Channel::getName() const {
	return _name;
}

const std::string& Channel::getTopic() const {
	return _topic;
}

void Channel::setTopic(const std::string& topic) {
	_topic = topic;
}

bool Channel::isTopicRestricted() const {
	return _topicRestricted;
}

void Channel::addMember(int fd) {
	_members.insert(fd);
	_invited.erase(fd);
}

void Channel::removeMember(int fd) {
	_members.erase(fd);
	_operators.erase(fd);
	_invited.erase(fd);
}

bool Channel::hasMember(int fd) const {
	std::set<int>::const_iterator it = _members.find(fd);
	return it != _members.end();
}

bool Channel::hasNoMembers() const {
	return _members.empty();
}

size_t Channel::getMemberCount() const {
	return _members.size();
}

const std::set<int>& Channel::getMembers() const {
	return _members;
}

void Channel::addOperator(int fd) {
	if (hasMember(fd))
		_operators.insert(fd);
}

void Channel::removeOperator(int fd) {
	_operators.erase(fd);
}

bool Channel::isOperator(int fd) const {
	std::set<int>::const_iterator it = _operators.find(fd);
	return it != _operators.end();
}