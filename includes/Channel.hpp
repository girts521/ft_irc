#ifndef CHANNEL_HPP
# define CHANNEL_HPP

# include <string>
# include <set>
# include <cstddef> 

// A channel is created when the first person joins it. There is no "create channel" command.
// The first person to join becomes operator.
// A channel is deleted when the last person leaves. (Through PART, QUIT, a kick, or a lost connection.)
// A client can be in many channels at the same time.
// Only members can send to a channel.

class Channel {
	private:
		std::string		_name;				// channel name, e.g. "#test" (as first typed)
		std::string		_topic;				// current topic, empty = no topic (TOPIC)
		std::set<int>	_members;			// fds of clients in the channel (JOIN/PART, broadcasting)
		std::set<int>	_operators;			// fds of channel admins, subset of _members (KICK/INVITE/TOPIC/MODE)

		std::set<int>	_invited;			// fds invited by an operator, allowed past +i (INVITE)
		bool			_invitedOnly;		// +i: only invited clients can JOIN
		bool			_topicRestricted;	// +t: only operators can change the topic

	public:
		Channel();
		explicit Channel(const std::string& name);	// must write Channel("#x"), not just "#x"
		Channel(const Channel& other);
		Channel& operator=(const Channel& other);
		~Channel();

		const	std::string&	getName() const;
		const	std::string&	getTopic() const;
		void					setTopic(const std::string& topic);
		bool					isTopicRestricted() const;

		void					addMember(int fd);
		void					removeMember(int fd);
		bool					hasMember(int fd) const;
		bool					hasNoMembers() const;
		size_t					getMemberCount() const;
		const std::set<int>&	getMembers() const;

		void					addOperator(int fd);
		void					removeOperator(int fd);
		bool					isOperator(int fd) const;
	};

#endif