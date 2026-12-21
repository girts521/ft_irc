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