NAME		:= ircserv

CXX			:= c++
CXXFLAGS	:= -std=c++98 -Wall -Wextra -Werror -Iincludes

SRCDIR		:= srcs
OBJDIR		:= obj
INCDIR		:= includes

SRCS		:= $(SRCDIR)/main.cpp \
			   $(SRCDIR)/Server.cpp \
			   $(SRCDIR)/Client.cpp \
			   $(SRCDIR)/Message.cpp \
			   $(SRCDIR)/Commands.cpp \
			   $(SRCDIR)/Channel.cpp
OBJS		:= $(SRCS:$(SRCDIR)/%.cpp=$(OBJDIR)/%.o)
DEPS		:= $(OBJS:.o=.d)

all: $(NAME)

$(NAME): $(OBJS)
	$(CXX) $(CXXFLAGS) $(OBJS) -o $(NAME)

$(OBJDIR)/%.o: $(SRCDIR)/%.cpp | $(OBJDIR)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

$(OBJDIR):
	mkdir -p $(OBJDIR)

-include $(DEPS)

clean:
	rm -rf $(OBJDIR)

fclean: clean
	rm -f $(NAME)

re: fclean all

.PHONY: all clean fclean re
