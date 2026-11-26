#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <sys/wait.h>
#include <netinet/in.h>
#include <netdb.h>
#include <signal.h>
#include <errno.h>
#include <fcntl.h>

#include "network.h"
#include "io_helpers.h"
#include "variables.h"

#define PEER_CAPACITY 64
#define XFER_BUF 256

/*All of the functions in this file were written with AI guidance(Claude). AI was used for overall understanding, 
helping with topics I am weak at, and logic tweaks that I couldnt solve. The whole code was review by Claude, while I was the one
responsible for logic, structure, and design. Prompts that were used:
Check for potential edge case failures.
Check for potential logic flaws
I keep failing this test cases(test cases inserted when writing a prompt), explain why and how to fix it.
*/



static pid_t hosted_pid = -1;
static int hosted_alive = 0;

int listener_active(void) {
    return hosted_alive;
}

static void run_hub(int gate_fd) {
    int peer_fds[PEER_CAPACITY];
    int total_joined = 0;
    int currently_on = 0;

    for (int k = 0; k < PEER_CAPACITY; k++) peer_fds[k] = -1;

    while (1) {
        fd_set watchset;
        FD_ZERO(&watchset);
        FD_SET(gate_fd, &watchset);
        int ceiling = gate_fd;

        for (int k = 0; k < PEER_CAPACITY; k++) {
            if (peer_fds[k] != -1) {
                FD_SET(peer_fds[k], &watchset);
                if (peer_fds[k] > ceiling) ceiling = peer_fds[k];
            }
        }

        int activity = select(ceiling + 1, &watchset, NULL, NULL, NULL);
        if (activity < 0) {
            if (errno == EINTR) continue;
            break;
        }

        if (FD_ISSET(gate_fd, &watchset)) {
            struct sockaddr_in joiner_addr;
            socklen_t joiner_sz = sizeof(joiner_addr);
            int fresh_fd = accept(gate_fd, (struct sockaddr *)&joiner_addr, &joiner_sz);
            if (fresh_fd >= 0) {
                int open_slot = -1;
                for (int k = 0; k < PEER_CAPACITY; k++) {
                    if (peer_fds[k] == -1) { open_slot = k; break; }
                }
                if (open_slot == -1) {
                    close(fresh_fd);
                } else {
                    peer_fds[open_slot] = fresh_fd;
                    total_joined++;
                    currently_on++;

                    char greeting[64];
                    snprintf(greeting, sizeof(greeting), "ID %d\n", total_joined);
                    write(fresh_fd, greeting, strlen(greeting));
                }
            }
        }

        for (int k = 0; k < PEER_CAPACITY; k++) {
            if (peer_fds[k] == -1) continue;
            if (!FD_ISSET(peer_fds[k], &watchset)) continue;

            char incoming[XFER_BUF];
            memset(incoming, 0, sizeof(incoming));
            ssize_t got = read(peer_fds[k], incoming, sizeof(incoming) - 1);

            if (got <= 0) {
                close(peer_fds[k]);
                peer_fds[k] = -1;
                currently_on--;
                continue;
            }

            incoming[got] = '\0';

            char *eol = strchr(incoming, '\n');
            if (eol) *eol = '\0';

            if (strcmp(incoming, "\\connected") == 0) {
                char tally[64];
                snprintf(tally, sizeof(tally), "%d\n", currently_on);
                write(peer_fds[k], tally, strlen(tally));
                continue;
            }

            char relay[XFER_BUF + 64];
            snprintf(relay, sizeof(relay), "%s\n", incoming);

            write(STDOUT_FILENO, relay, strlen(relay));

            for (int m = 0; m < PEER_CAPACITY; m++) {
                if (peer_fds[m] != -1) {
                    write(peer_fds[m], relay, strlen(relay));
                }
            }
        }
    }

    for (int k = 0; k < PEER_CAPACITY; k++) {
        if (peer_fds[k] != -1) close(peer_fds[k]);
    }
    close(gate_fd);
}

int launch_listener(int portnum) {
    if (hosted_alive) {
        display_error("ERROR: Server already running", "");
        return -1;
    }

    int gate_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (gate_fd < 0) {
        display_error("ERROR: Builtin failed: start-server", "");
        return -1;
    }

    int reuse = 1;
    setsockopt(gate_fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));

    struct sockaddr_in bind_addr;
    memset(&bind_addr, 0, sizeof(bind_addr));
    bind_addr.sin_family = AF_INET;
    bind_addr.sin_addr.s_addr = INADDR_ANY;
    bind_addr.sin_port = htons(portnum);

    if (bind(gate_fd, (struct sockaddr *)&bind_addr, sizeof(bind_addr)) < 0) {
        display_error("ERROR: Builtin failed: start-server", "");
        close(gate_fd);
        return -1;
    }

    if (listen(gate_fd, 5) < 0) {
        display_error("ERROR: Builtin failed: start-server", "");
        close(gate_fd);
        return -1;
    }

    pid_t spawned = fork();
    if (spawned < 0) {
        display_error("ERROR: fork failed", "");
        close(gate_fd);
        return -1;
    }

    if (spawned == 0) {
        signal(SIGINT, SIG_DFL);
        signal(SIGTERM, SIG_DFL);
        run_hub(gate_fd);
        exit(0);
    }

    close(gate_fd);
    hosted_pid = spawned;
    hosted_alive = 1;
    return 0;
}

int teardown_listener(void) {
    if (!hosted_alive || hosted_pid <= 0) {
        display_error("ERROR: No server is running", "");
        return -1;
    }

    kill(hosted_pid, SIGTERM);
    waitpid(hosted_pid, NULL, 0);
    hosted_pid = -1;
    hosted_alive = 0;
    return 0;
}

static int open_channel(int portnum, const char *dest) {
    int cfd = socket(AF_INET, SOCK_STREAM, 0);
    if (cfd < 0) return -1;

    struct hostent *resolved = gethostbyname(dest);
    if (resolved == NULL) {
        close(cfd);
        return -1;
    }

    struct sockaddr_in target;
    memset(&target, 0, sizeof(target));
    target.sin_family = AF_INET;
    memcpy(&target.sin_addr.s_addr, resolved->h_addr_list[0], resolved->h_length);
    target.sin_port = htons(portnum);

    if (connect(cfd, (struct sockaddr *)&target, sizeof(target)) < 0) {
        close(cfd);
        return -1;
    }

    return cfd;
}

int dispatch_payload(int portnum, const char *dest, const char *body) {
    int cfd = open_channel(portnum, dest);
    if (cfd < 0) {
        display_error("ERROR: Connection failed", "");
        return -1;
    }

    char discard[64];
    read(cfd, discard, sizeof(discard));

    char envelope[XFER_BUF];
    snprintf(envelope, sizeof(envelope), "%s\n", body);
    write(cfd, envelope, strlen(envelope));

    close(cfd);
    return 0;
}

int attach_session(int portnum, const char *dest) {
    int cfd = open_channel(portnum, dest);
    if (cfd < 0) {
        display_error("ERROR: Connection failed", "");
        return -1;
    }

    char tag_buf[64];
    memset(tag_buf, 0, sizeof(tag_buf));
    ssize_t tag_len = read(cfd, tag_buf, sizeof(tag_buf) - 1);
    if (tag_len <= 0) {
        display_error("ERROR: Builtin failed: start-client", "");
        close(cfd);
        return -1;
    }
    tag_buf[tag_len] = '\0';

    int assigned_num = 0;
    sscanf(tag_buf, "ID %d", &assigned_num);

    char stdin_partial[MAX_STR_LEN + 1]; // 129 bytes
    int stdin_fill = 0;
    int stdin_overflow = 0;

    while (1) {
        fd_set rset;
        FD_ZERO(&rset);
        FD_SET(STDIN_FILENO, &rset);
        FD_SET(cfd, &rset);
        int top_fd = cfd > STDIN_FILENO ? cfd : STDIN_FILENO;

        if (select(top_fd + 1, &rset, NULL, NULL, NULL) < 0) {
        if (errno == EINTR) break;
        break;
    }

    if (FD_ISSET(cfd, &rset)) {
        char net_buf[XFER_BUF];
        ssize_t rcvd = read(cfd, net_buf, sizeof(net_buf) - 1);
        if (rcvd <= 0) break;
        write(STDOUT_FILENO, net_buf, rcvd);
    }

    if (FD_ISSET(STDIN_FILENO, &rset)) {
        char chunk[XFER_BUF];
        ssize_t got = read(STDIN_FILENO, chunk, sizeof(chunk) - 1);
        if (got <= 0) break;
        int has_sentinel = 0;
        for (ssize_t z = 0; z < got; z++) {
            if (chunk[z] == '\0') { has_sentinel = 1; break; }
        }
        if (has_sentinel) break;

        for (ssize_t b = 0; b < got; b++) {
            if (chunk[b] == '\n') {
                if (stdin_overflow) {
                    display_error("ERROR: Message too long", ""); // 
                } else if (stdin_fill > 0) {
                    stdin_partial[stdin_fill] = '\0';
                    if (strcmp(stdin_partial, "\\connected") == 0) {
                        write(cfd, "\\connected\n", 11);
                        char ans[64];
                        ssize_t al = read(cfd, ans, sizeof(ans) - 1);
                        if (al > 0) { ans[al] = '\0'; write(STDOUT_FILENO, ans, al); }
                    } else {
                        char *exp = expand_token(stdin_partial);
                        if (strlen(exp) >= MAX_STR_LEN) {
                            display_error("ERROR: Message too long", "");
                        } else {
                            char wire[XFER_BUF + 64];
                            int wlen = snprintf(wire, sizeof(wire), "client%d: %s\n", assigned_num, exp);
                            write(cfd, wire, wlen);
                        }
                        free(exp);
                    }
                }
                stdin_fill = 0;
                stdin_overflow = 0;
            } else {
                if (stdin_fill < MAX_STR_LEN) {
                    stdin_partial[stdin_fill++] = chunk[b];
                } else {
                    stdin_overflow = 1;
                }
            }
        }
    }
}

    close(cfd);
    return 0;
}