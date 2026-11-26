#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <dirent.h>
#include <sys/stat.h>
#include <limits.h>
#include <ctype.h>
#include <pwd.h>
#include "builtins.h"
#include "io_helpers.h"
#include "variables.h"
#include <signal.h>
#include <errno.h>
#include "commands.h"
#include "network.h"

bn_ptr check_builtin(const char *cmd) {
    ssize_t cmd_num = 0;
    while (cmd_num < BUILTINS_COUNT) {
        if (strncmp(BUILTINS[cmd_num], cmd, MAX_STR_LEN) == 0) {
            return BUILTINS_FN[cmd_num];
        }
        cmd_num++;
    }
    return NULL; 
}

ssize_t bn_echo(char **tokens) {
    ssize_t index = 1;
    if (tokens[index] != NULL) {
        display_message(tokens[index]);
        index += 1;
    }
    while (tokens[index] != NULL) {
        display_message(" ");
        display_message(tokens[index]);
        index += 1;
    }
    display_message("\n");
    return 0;
}

static void resolve_path(const char *input, char *out) {
    out[0] = '\0';
    if (!input) return;

    int is_absolute = (input[0] == '/');

    char temp[MAX_STR_LEN * 3];
    strcpy(temp, input);

    char *token = strtok(temp, "/");
    int first = 1;

    if (is_absolute) {
        strcat(out, "/");
    }

    while (token) {
        int len = strlen(token);
        int only_dots = 1;

        for (int i = 0; i < len; i++) {
            if (token[i] != '.') {
                only_dots = 0;
                break;
            }
        }

        if (!first) strcat(out, "/");

        if (only_dots && len > 2) {
            for (int i = 0; i < len - 1; i++) {
                strcat(out, "..");
                if (i < len - 2) strcat(out, "/");
            }
        } else {
            strcat(out, token);
        }

        first = 0;
        token = strtok(NULL, "/");
    }
}

//the code below was written using the help of AI(gemini) for overall guidance with logic and code execution(partly done by me partly by AI)
//the overall logic was still decided by me.
ssize_t bn_wc(char **tokens) {
    FILE *file = NULL;
    if (tokens[1] == NULL) {
        if (isatty(STDIN_FILENO)) {
            display_error("ERROR: No input source provided", "");
            return 0;
        }
        file = stdin; 
    } else if (tokens[2] != NULL) {
        display_error("ERROR: Too many arguments: wc takes a single file", "");
        return 0;
    } else {
        char resolved_path[MAX_STR_LEN * 3];
        resolve_path(tokens[1], resolved_path);
        file = fopen(resolved_path, "r");
        if (file == NULL) {
            display_error("ERROR: Cannot open file", "");
            return 0;
        }
    }

    unsigned long word_count = 0, char_count = 0, newline_count = 0;
    int in_word = 0, ch;
    while ((ch = fgetc(file)) != EOF) {
        char_count++;
        if (ch == '\n') newline_count++;
        if (isspace(ch)) in_word = 0; 
        else if (!in_word) { in_word = 1; word_count++; }
    }
    
    if (file != stdin) fclose(file);

    char out_buf[128];
    snprintf(out_buf, sizeof(out_buf), "word count %lu\ncharacter count %lu\nnewline count %lu\n", 
             word_count, char_count, newline_count);
    display_message(out_buf);
    return 0;
}

ssize_t bn_cd(char **tokens) {

    if (tokens[1] != NULL && tokens[2] != NULL) {
        display_error("ERROR: Too many arguments: cd takes a single path", "");
        return 0;
    }

    const char *target_path = tokens[1];

    if (target_path == NULL) {
        target_path = get_variable("HOME");

        if (target_path == NULL || target_path[0] == '\0') {
            target_path = getenv("HOME");
        }
        if (target_path == NULL || target_path[0] == '\0') {
            struct passwd *pw = getpwuid(getuid());
            if (pw != NULL) {
                target_path = pw->pw_dir;
            }
        }
        if (target_path == NULL || target_path[0] == '\0') {
            return 0;
        }
    }

    char resolved_path[MAX_STR_LEN * 3];
    resolve_path(target_path, resolved_path);

    if (chdir(resolved_path) != 0) {
        display_error("ERROR: Invalid path", "");
    }

    return 0;
}

static int is_valid_int(const char *str) {
    if (str == NULL || *str == '\0') return 0;
    for (int i = 0; str[i] != '\0'; i++) {
        if (!isdigit((unsigned char)str[i])) return 0;
    }
    return 1;
}
// Following code was not written by the AI necessarily, but worked closely with it for a second opinion and overall guidance. 
static int ls_recursive(const char *path, int current_depth, int max_depth, int show_hidden, const char *filter) {
    DIR *dir = opendir(path);
    if (dir == NULL) {
        struct stat statbuf;
        if (stat(path, &statbuf) == 0 && S_ISREG(statbuf.st_mode)) {
            const char *base = strrchr(path, '/');
            display_message((char *)(base ? base + 1 : path));
            display_message("\n");
            return 0;
        }
        return -1; 
    }

    struct dirent *entry;
    char next_path[MAX_STR_LEN * 3]; 
    char *entries[1024];
    char *dirs_to_recurse[1024]; //to track independently of the filter
    int count = 0;
    int dir_count = 0;

    while ((entry = readdir(dir)) != NULL) {
        if (!show_hidden &&
            entry->d_name[0] == '.' &&
            strcmp(entry->d_name, ".") != 0 &&
            strcmp(entry->d_name, "..") != 0){continue;}
        

        // Tack directories regardless of the filter output    
        if (strcmp(entry->d_name, ".") != 0 && strcmp(entry->d_name, "..") != 0) {
            if (dir_count < 1024) {
                dirs_to_recurse[dir_count++] = strdup(entry->d_name);
            }
        }

        int matches_filter = 1;
        if (filter != NULL && strstr(entry->d_name, filter) == NULL) {
            matches_filter = 0;
        }

        if (matches_filter && count < 1024) {
            entries[count++] = strdup(entry->d_name);
        }
    }
    
    // Sort alphabetically
    for (int i = 0; i < count - 1; i++) {
        for (int j = i + 1; j < count; j++) {
            if (strcmp(entries[i], entries[j]) > 0) {
                char *temp = entries[i];
                entries[i] = entries[j];
                entries[j] = temp;
            }
        }
    }

    // Print
    for (int i = 0; i < count; i++) {
        display_message(entries[i]);
        display_message("\n");
    }

    // Recurse
    if (current_depth + 1 <= max_depth) {
        // Sort directories
        for (int i = 0; i < dir_count - 1; i++) {
            for (int j = i + 1; j < dir_count; j++) {
                if (strcmp(dirs_to_recurse[i], dirs_to_recurse[j]) > 0) {
                    char *temp = dirs_to_recurse[i];
                    dirs_to_recurse[i] = dirs_to_recurse[j];
                    dirs_to_recurse[j] = temp;
                }
            }
        }

        for (int i = 0; i < dir_count; i++) {
            snprintf(next_path, sizeof(next_path), "%s/%s", path, dirs_to_recurse[i]);
            struct stat statbuf;
            if (stat(next_path, &statbuf) == 0 && S_ISDIR(statbuf.st_mode)) {
                ls_recursive(next_path, current_depth + 1, max_depth, show_hidden, filter);
            }
        }
    }

    // Cleanup memory
    for (int i = 0; i < count; i++) free(entries[i]);
    for (int i = 0; i < dir_count; i++) free(dirs_to_recurse[i]);
    closedir(dir);
    return 0;
}

ssize_t bn_ls(char **tokens) {
    int show_hidden = 0, is_recursive = 0, depth = -1; 
    char *filter = NULL, *path = NULL;

    int i = 1;
    while (tokens[i] != NULL) {
        if (strcmp(tokens[i], "--a") == 0) show_hidden = 1;
        else if (strcmp(tokens[i], "--rec") == 0) is_recursive = 1;
        else if (strcmp(tokens[i], "--f") == 0) {
            if (tokens[i + 1] != NULL) filter = tokens[++i];
        } else if (strcmp(tokens[i], "--d") == 0) {
            if (tokens[i + 1] != NULL && is_valid_int(tokens[i + 1])) {
                depth = atoi(tokens[++i]);
            } else {
                return -1; 
            }
        } else {
            if (path == NULL) {
                path = tokens[i];
            } else {
                display_error("ERROR: Too many arguments: ls takes a single path", "");
                return 0; 
            }
        }
        i++;
    }

    if (path == NULL) path = ".";

    if (depth != -1 && !is_recursive) return -1; 

    char resolved_path[MAX_STR_LEN * 3];
    resolve_path(path, resolved_path);

    int max_depth = is_recursive ? ((depth == -1) ? INT_MAX : depth) : 0;
    int res = ls_recursive(resolved_path, 0, max_depth, show_hidden, filter);
    
    if (res == -1) {
        display_error("ERROR: Invalid path", "");
    }
    return 0;
}

ssize_t bn_cat(char **tokens) {
    FILE *file = NULL;
    if (tokens[1] == NULL) {
        if (isatty(STDIN_FILENO)) {
            display_error("ERROR: No input source provided", "");
            return 0;
        }
        file = stdin;
    } else if (tokens[2] != NULL) {
        display_error("ERROR: Too many arguments: cat takes a single file", "");
        return 0;
    } else {
        char resolved_path[MAX_STR_LEN * 3];
        resolve_path(tokens[1], resolved_path);
        file = fopen(resolved_path, "r");
        if (file == NULL) {
            display_error("ERROR: Cannot open file", "");
            return 0;
        }
    }

    int ch;
    while ((ch = fgetc(file)) != EOF) {
        char c = (char)ch;
        write(STDOUT_FILENO, &c, 1);
    }
    
    if (file != stdin) fclose(file);
    return 0;
}

ssize_t bn_ps(char **tokens) {
    if (tokens[1] != NULL) {
        display_error("ERROR: Too many arguments: ps takes no arguments", "");
        return 0;
    }
    print_all_processes();
    return 0;
}

ssize_t bn_kill(char **tokens) {
    if (tokens[1] == NULL) {
        display_error("ERROR: Missing PID", "");
        return 0;
    }
    if (tokens[2] != NULL && tokens[3] != NULL) {
        display_error("ERROR: Too many arguments: kill takes a pid and optional signal", "");
        return 0;
    }

    char *endptr;
    errno = 0;
    long pid = strtol(tokens[1], &endptr, 10);
    if (errno != 0 || *endptr != '\0' || pid <= 0 || pid > INT_MAX) {
        display_error("ERROR: Invalid PID", "");
        return 0;
    }

    int sig = SIGTERM; 
    if (tokens[2] != NULL) {
        errno = 0;
        long parsed_sig = strtol(tokens[2], &endptr, 10);
        if (errno != 0 || *endptr != '\0' || parsed_sig < 0 || parsed_sig > INT_MAX) {
            display_error("ERROR: Invalid signal specified", "");
            return 0;
        }
        sig = (int)parsed_sig;
    }

    if (kill((pid_t)pid, sig) == -1) {
        if (errno == ESRCH) display_error("ERROR: The process does not exist", "");
        else if (errno == EINVAL) display_error("ERROR: Invalid signal specified", "");
        else display_error("ERROR: kill failed", "");
    }
    return 0;
}

ssize_t bn_start_server(char **tokens) {
    if (tokens[1] == NULL) {
        display_error("ERROR: No port provided", "");
        return 0;
    }
    int portnum = atoi(tokens[1]);
    if (portnum <= 0) {
        display_error("ERROR: Invalid port", "");
        return 0;
    }
    launch_listener(portnum);
    return 0;
}

ssize_t bn_close_server(char **tokens) {
    (void)tokens;
    teardown_listener();
    return 0;
}

ssize_t bn_send(char **tokens) {
    if (tokens[1] == NULL) {
        display_error("ERROR: No port provided", "");
        return 0;
    }
    if (tokens[2] == NULL) {
        display_error("ERROR: No hostname provided", "");
        return 0;
    }
    if (tokens[3] == NULL) {
        display_error("ERROR: No message provided", "");
        return 0;
    }

    int portnum = atoi(tokens[1]);
    char *dest = tokens[2];

    size_t total_len = 0;
    for (int idx = 3; tokens[idx] != NULL; idx++) {
        total_len += strlen(tokens[idx]);
        if (tokens[idx + 1] != NULL) total_len++;
    }

    if (total_len >= 128) {
        display_error("ERROR: Message too long", "");
        return 0;
    }

    char assembled[MAX_STR_LEN + 1];
    assembled[0] = '\0';
    for (int idx = 3; tokens[idx] != NULL; idx++) {
        if (idx > 3) strncat(assembled, " ", sizeof(assembled) - strlen(assembled) - 1);
        strncat(assembled, tokens[idx], sizeof(assembled) - strlen(assembled) - 1);
    }

    dispatch_payload(portnum, dest, assembled);
    return 0;
}

ssize_t bn_start_client(char **tokens) {
    if (tokens[1] == NULL) {
        display_error("ERROR: No port provided", "");
        return 0;
    }
    if (tokens[2] == NULL) {
        display_error("ERROR: No hostname provided", "");
        return 0;
    }
    int portnum = atoi(tokens[1]);
    char *dest = tokens[2];
    attach_session(portnum, dest);
    return 0;
}