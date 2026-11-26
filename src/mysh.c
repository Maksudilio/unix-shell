#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>
#include <ctype.h>
#include <fcntl.h>
#include <sys/wait.h>
#include <signal.h>
#include "commands.h"
#include <errno.h>
#include "builtins.h"
#include "io_helpers.h"
#include "variables.h"
#include "network.h"





// You can remove __attribute__((unused)) once argc and argv are used.
//The following code was changed with the help of Gemini using may prompts after augmenting the get_input function from io.helpers.c

//This complex main function was created with the help of AI(gemini), cannot provide exact prompts because it took 10s of prompts
//and small changes in order to build. While a lot of designer choices are mine(with ai feedback), the implementation was done with
// a lot of ai help. 

static volatile sig_atomic_t sigint_received = 0;

static void sigint_handler(int sig) {
    (void)sig;
    sigint_received = 1;
}

int main(__attribute__((unused)) int argc, 
         __attribute__((unused)) char* argv[]) {
    char *prompt = "mysh$ ";
    char input_buf[MAX_STR_LEN + 2];
    char *token_arr[MAX_STR_LEN] = {NULL};
    int next_job_id = 1;

    struct sigaction sa;
    sa.sa_handler = sigint_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;  // Do NOT set SA_RESTART — we want read() to be interrupted
    if (sigaction(SIGINT, &sa, NULL) == -1) {
        display_error("ERROR: sigaction failed", "");
        return 1;
    }

    while (1) {
        int status;
        pid_t reaped_pid;
        while ((reaped_pid = waitpid(-1, &status, WNOHANG)) > 0) {
            int job_id = 0;
            char *job_string = NULL;
            int remaining = remove_process(reaped_pid, &job_id, &job_string);
            
            if (job_id > 0 && remaining == 0) {
                char msg[512];
                snprintf(msg, sizeof(msg), "[%d]+ Done %s\n", job_id, job_string ? job_string : "unknown");
                display_message(msg);
            }
            if (job_string) free(job_string);
        }

        if (!has_background_jobs()) {
            next_job_id = 1;
        }

        display_message(prompt);
        int ret = get_input(input_buf);

        if (ret == 0) break; 
        if (ret == -1) continue;
        if (ret == -2) { 
            sigint_received = 0;
            display_message("\n"); 
            continue;
        }

        char *newline = strchr(input_buf, '\n');
        if (newline) *newline = '\0';
        char *carriage = strchr(input_buf, '\r');
        if (carriage) *carriage = '\0';

        ssize_t token_count = tokenize_input(input_buf, token_arr);
        if (token_count == 0) continue;

        char *expanded_tokens[MAX_STR_LEN] = {NULL};
        int exp_count = 0;
        char *job_string = NULL;
        
        for (int i = 0; i < token_count; i++) {
            char *exp = expand_token(token_arr[i]);
            if (exp[0] != '\0' || i == 0) {
                expanded_tokens[exp_count++] = exp;
            } else {
                free(exp);
            }
        }
        expanded_tokens[exp_count] = NULL;

        if (exp_count == 0 || expanded_tokens[0][0] == '\0') {
            goto cleanup_tokens;
        }

        for (int i = 0; i < exp_count - 1; i++) {
            if (strcmp(expanded_tokens[i], "&") == 0) {
                display_error("ERROR: Invalid syntax, & must be at the end", "");
                goto cleanup_tokens;
            }
        }

        int is_background = 0;
        if (strcmp(expanded_tokens[exp_count - 1], "&") == 0) {
            is_background = 1;
            free(expanded_tokens[exp_count - 1]);
            expanded_tokens[exp_count - 1] = NULL;
            exp_count--;
        }

        if (exp_count == 0) goto cleanup_tokens;

        int syntax_err = 0;
        if (strcmp(expanded_tokens[0], "|") == 0 || strcmp(expanded_tokens[exp_count - 1], "|") == 0) {
            syntax_err = 1;
        }
        for (int i = 0; i < exp_count; i++) {
            if (expanded_tokens[i] && strcmp(expanded_tokens[i], "|") == 0) {
                if (i + 1 < exp_count && expanded_tokens[i+1] && strcmp(expanded_tokens[i+1], "|") == 0) {
                    syntax_err = 1;
                }
            }
        }
        if (syntax_err) {
            display_error("ERROR: Invalid pipe syntax", "");
            goto cleanup_tokens;
        }

        size_t js_len = 0;
        for (int i = 0; i < exp_count; i++) js_len += strlen(expanded_tokens[i]) + 1;
        job_string = malloc(js_len + 1);
        if (job_string) {
            job_string[0] = '\0';
            for (int i = 0; i < exp_count; i++) {
                strcat(job_string, expanded_tokens[i]);
                if (i < exp_count - 1) strcat(job_string, " ");
            }
        }

        char **commands[MAX_STR_LEN];
        int num_cmds = 1;
        commands[0] = &expanded_tokens[0];

        for (int i = 0; i < exp_count; i++) {
            if (expanded_tokens[i] && strcmp(expanded_tokens[i], "|") == 0) {
                free(expanded_tokens[i]); 
                expanded_tokens[i] = NULL; 
                num_cmds++;
                commands[num_cmds - 1] = &expanded_tokens[i + 1];
            }
        }

        int executed_in_parent = 0;
        char *cmd = commands[0][0];

        if (num_cmds == 1 && !is_background && cmd != NULL) {
            char *eq_sign = strchr(cmd, '=');
            
            if (strcmp(cmd, "exit") == 0) {
                if (job_string) free(job_string);
                for (int i = 0; i < exp_count; i++) if (expanded_tokens[i]) free(expanded_tokens[i]);
                if (listener_active()) teardown_listener();
                free_all_processes(); 
                free_all_variables();
                return 0;
            }
            else if (strcmp(cmd, "cd") == 0) {
                bn_cd(commands[0]);
                executed_in_parent = 1;
            } 
            else if (strcmp(cmd, "start-server") == 0) {
                bn_start_server(commands[0]);
                executed_in_parent = 1;
            }
            else if (strcmp(cmd, "close-server") == 0) {
                bn_close_server(commands[0]);
                executed_in_parent = 1;
            }
            else if (strcmp(cmd, "send") == 0) {
                bn_send(commands[0]);
                executed_in_parent = 1;
            }
            else if (strcmp(cmd, "start-client") == 0) {
                bn_start_client(commands[0]);
                executed_in_parent = 1;
            }
            else if (eq_sign != NULL && eq_sign != cmd) {
                *eq_sign = '\0';
                char *key = cmd;
                char *value = eq_sign + 1;
                int valid_key = (isalpha((unsigned char)key[0]) || key[0] == '_');
                for (size_t i = 1; key[i] != '\0' && valid_key; i++) {
                    if (!(isalnum((unsigned char)key[i]) || key[i] == '_')) valid_key = 0;
                }
                if (valid_key) add_variable(key, value);
                else display_error("ERROR: Invalid variable name", "");
                *eq_sign = '='; 
                executed_in_parent = 1;
            }
        }

        if (!executed_in_parent && cmd != NULL) {
            int pipes[MAX_STR_LEN][2]; 
            int pipe_failed = 0;
            
            for (int i = 0; i < num_cmds - 1; i++) {
                if (pipe(pipes[i]) == -1) {
                    display_error("ERROR: pipe failed", "");
                    pipe_failed = 1;
                    for (int j = 0; j < i; j++) { close(pipes[j][0]); close(pipes[j][1]); }
                    break;
                }
            }
            
            if (!pipe_failed) {
                pid_t pids[MAX_STR_LEN];
                int current_job_id = is_background ? next_job_id++ : 0;
                int launched = 0; 
                int fork_failed = 0;

                for (int i = 0; i < num_cmds; i++) {
                    pids[i] = fork();
                    
                    if (pids[i] < 0) {
                        display_error("ERROR: fork failed", "");
                        fork_failed = 1;
                        break; 
                    } 
                    else if (pids[i] == 0) { 
                        sa.sa_handler = SIG_DFL;
                        sigaction(SIGINT, &sa, NULL);

                        if (is_background && i == 0) {
                            int null_fd = open("/dev/null", O_RDONLY);
                            if (null_fd != -1) {
                                if(dup2(null_fd, STDIN_FILENO) == -1) exit(1);
                                close(null_fd);
                            } else { exit(1); }
                        }

                        if (i > 0) { if(dup2(pipes[i-1][0], STDIN_FILENO) == -1) exit(1); }
                        if (i < num_cmds - 1) { if(dup2(pipes[i][1], STDOUT_FILENO) == -1) exit(1); }

                        for (int j = 0; j < num_cmds - 1; j++) {
                            close(pipes[j][0]); close(pipes[j][1]);
                        }

                        char *child_cmd = commands[i][0];
                        char *child_eq = child_cmd ? strchr(child_cmd, '=') : NULL;

                        if (!child_cmd || strcmp(child_cmd, "exit") == 0) exit(0);
                        
                        if (child_eq != NULL && child_eq != child_cmd) {
                            *child_eq = '\0';
                            char *key = child_cmd;
                            char *value = child_eq + 1;
                            int valid_key = (isalpha((unsigned char)key[0]) || key[0] == '_');
                            for (size_t k = 1; key[k] != '\0' && valid_key; k++) {
                                if (!(isalnum((unsigned char)key[k]) || key[k] == '_')) valid_key = 0;
                            }
                            if (valid_key) add_variable(key, value);
                            else display_error("ERROR: Invalid variable name", "");
                            exit(0);
                        } 

                        bn_ptr builtin_fn = check_builtin(child_cmd);

                        if (builtin_fn != NULL) {
                            // Run builtin and check for failure (-1)
                            if (builtin_fn(commands[i]) == -1) {
                                display_error("ERROR: Builtin failed: ", child_cmd);
                                exit(1);
                            }
                            exit(0); // Success exit
                        } else {
                            execvp(child_cmd, commands[i]);
                            display_error("ERROR: Unknown command: ", child_cmd);
                            exit(1);
                        }
                    } 
                    else { 
                        add_process(pids[i], current_job_id, commands[i][0], job_string ? job_string : "");
                        launched++;
                    }
                }

                for (int i = 0; i < num_cmds - 1; i++) {
                    close(pipes[i][0]); close(pipes[i][1]);
                }

                if (fork_failed) {
                    // kill and clean up partial pipelines to prevent hangs/zombies
                    for (int i = 0; i < launched; i++) {
                        kill(pids[i], SIGKILL);
                        waitpid(pids[i], NULL, 0);
                        int dummy_job_id; char *dummy_str = NULL;
                        remove_process(pids[i], &dummy_job_id, &dummy_str);
                        if (dummy_str) free(dummy_str);
                    }
                } 
                else {
                    if (is_background) {
                        if (launched > 0) {
                            char bg_msg[128];
                            snprintf(bg_msg, sizeof(bg_msg), "[%d] %ld\n", current_job_id, (long)pids[launched - 1]);
                            display_message(bg_msg);
                        }
                    } 
                    else{
                        for (int w = 0; w < launched; w++) {
                            int st;
                            pid_t wpid;
                            while ((wpid = waitpid(pids[w], &st, 0)) == -1 && errno == EINTR) {
                                continue;
                            }
                            
                            if (wpid > 0) {
                                int dummy_id;
                                char *dummy_str = NULL;
                                remove_process(wpid, &dummy_id, &dummy_str);
                                if (dummy_str) free(dummy_str);
                            }
                        }

                        if (sigint_received) {
                            display_message("\n");
                            sigint_received = 0;
                        }
                    }
                }
            }
        }   

cleanup_tokens:
        if (job_string) free(job_string);
        for (int i = 0; i < exp_count; i++) {
            if (expanded_tokens[i]) free(expanded_tokens[i]);
        }
    }

    if (listener_active()) teardown_listener();
    free_all_processes(); 
    free_all_variables();
    return 0;
}