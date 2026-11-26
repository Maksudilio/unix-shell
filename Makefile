CC      = gcc
CFLAGS  = -g -Wall -Wextra -Werror -fsanitize=address,leak,object-size,bounds-strict,undefined -fsanitize-address-use-after-scope
SRC_DIR = src
OBJS    = $(addprefix $(SRC_DIR)/,mysh.o builtins.o variables.o io_helpers.o commands.o network.o)
HDRS    = $(wildcard $(SRC_DIR)/*.h)

all: mysh

mysh: $(OBJS)
	$(CC) $(CFLAGS) -o $@ $^

$(SRC_DIR)/%.o: $(SRC_DIR)/%.c $(HDRS)
	$(CC) $(CFLAGS) -c $< -o $@

test: mysh
	python3 -m pytest tests -q

clean:
	rm -f $(SRC_DIR)/*.o mysh

.PHONY: all test clean
