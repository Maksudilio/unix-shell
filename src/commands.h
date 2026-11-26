#ifndef __COMMANDS_H__
#define __COMMANDS_H__

#include <sys/types.h>

typedef struct ProcessNode {
    pid_t pid;
    int job_id;         // 0 if fg
    char *cmd_name;
    char *job_string;
    struct ProcessNode *next;
} ProcessNode;

void add_process(pid_t pid, int job_id, const char *cmd_name, const char *job_string);
int remove_process(pid_t pid, int *job_id_out, char **job_string_out);
void print_all_processes();
void free_all_processes(void);
int has_background_jobs(void);

#endif