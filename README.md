# mysh: a Unix-style shell in C

A small interactive shell written in C (about 1,400 lines) that runs external programs, supports pipes and
background jobs, handles `SIGINT`, and includes a TCP chat server and client built on `select()`.

## Features

- **Process control:** runs external commands with `fork` / `exec` / `waitpid`.
- **Pipes:** chain commands with `|`.
- **Background jobs:** append `&` to run a command in the background; `ps` lists running jobs.
- **Shell variables:** `NAME=value`, expanded as `$NAME`.
- **Signal handling:** `Ctrl+C` interrupts the foreground command without killing the shell.
- **Built-in commands:**

| Command | What it does |
|---|---|
| `echo` | print arguments (with variable expansion) |
| `cd` | change directory (no argument goes to `$HOME`) |
| `cat` | print a file |
| `wc` | count words, characters and lines in a file |
| `ls` | list a directory; flags `--rec` (recursive), `--d <depth>`, `--f <substring>` filter |
| `ps` | list the shell's background jobs |
| `kill <pid> [signal]` | send a signal to a process |
| `start-server <port>` | start a chat server |
| `close-server` | stop the chat server |
| `start-client <port> <host>` | connect to a chat server |
| `send <port> <host> <message>` | send one message to a server |

## Build and run

Requires `gcc` and `make` on Linux or macOS.

```sh
make          # builds ./mysh
./mysh
```

Example session:

```
mysh$ NAME=world
mysh$ echo hello $NAME
hello world
mysh$ ls --rec --d 2 src | wc
mysh$ sleep 30 &
mysh$ ps
```

Chat example (three terminals):

```
# terminal 1                       # terminal 2                       # terminal 3
mysh$ start-server 5000            mysh$ start-client 5000 localhost  mysh$ start-client 5000 localhost
```

Anything typed in one client is relayed to the other connected clients.

## Code quality

The Makefile compiles with `-Wall -Wextra -Werror` and **AddressSanitizer, LeakSanitizer and UndefinedBehaviorSanitizer**
enabled, so memory errors, leaks and undefined behaviour fail loudly.

## Tests

The test suite drives the real `mysh` binary through subprocess sessions and also asserts that no sanitizer report
appears on stderr.

```sh
pip install pytest
make test
```

- 46 automated tests covering built-ins, variables, pipes, background jobs, signals and the chat server
- 80% line coverage measured with `gcov`
- 0 sanitizer reports across the suite

## Project layout

```
src/        shell sources (mysh.c, builtins.c, commands.c, variables.c, io_helpers.c, network.c)
tests/      pytest suite
Makefile
```

## License

MIT. See [LICENSE](LICENSE).
