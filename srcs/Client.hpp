class Client {
    public:
        Client();
        explicit Client(int fd);
        Client(const Client& other);
        Client& operator=(const Client& other);
        ~Client();

        // getters / setters
        int                getFd() const;
        const std::string& getNick() const;
        void               setNick(const std::string& nick);
        // same for username, realname, hostname, passOk, registered ...

        // buffering (step 6)
        void appendData(const char* data, size_t n);
        bool extractLine(std::string& line);

        // "nick!user@host", the prefix on every message you relay from this client
        std::string getPrefix() const;
};
