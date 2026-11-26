#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "commands.h"
#include "io_helpers.h"

static ProcessNode *process_list_head = NULL;

void add_process(pid_t pid, int job_id, const char *cmd_name, const char *job_string) {
    ProcessNode *node = malloc(sizeof(ProcessNode));
    if (!node) return; // alloc check
    
    node->pid = pid;
    node->job_id = job_id;
    node->cmd_name = cmd_name ? strdup(cmd_name) : strdup("");
    node->job_string = job_string ? strdup(job_string) : strdup("");
    
    if (!node->cmd_name || !node->job_string) {
        if (node->cmd_name) free(node->cmd_name);
        if (node->job_string) free(node->job_string);
        free(node);
        return;
    }
    
    // push front
    node->next = process_list_head;
    process_list_head = node;
}

int remove_process(pid_t pid, int *job_id_out, char **job_string_out) {
    if (job_id_out) *job_id_out = 0;
    if (job_string_out) *job_string_out = NULL;

    ProcessNode *curr = process_list_head;
    ProcessNode *prev = NULL;
    int target_job_id = -1;

    while (curr != NULL) {
        if (curr->pid == pid) {
            target_job_id = curr->job_id;
            if (job_id_out) *job_id_out = curr->job_id;
            if (job_string_out && curr->job_string) {
                *job_string_out = strdup(curr->job_string);
            }

            // unlink
            if (prev) prev->next = curr->next;
            else process_list_head = curr->next;

            free(curr->cmd_name);
            free(curr->job_string);
            free(curr);
            break; 
        }
        prev = curr;
        curr = curr->next;
    }

    if (target_job_id == -1) return -1; // pid not found

    // count remaining siblings
    int remaining = 0;
    curr = process_list_head;
    while (curr != NULL) {
        if (curr->job_id == target_job_id && target_job_id > 0) remaining++;
        curr = curr->next;
    }
    return remaining;
}

void print_all_processes() {
    ProcessNode *curr = process_list_head;
    while (curr != NULL) {
        if (curr->job_id > 0) {
            char buf[256];
            snprintf(buf, sizeof(buf), "%s %ld\n", curr->cmd_name, (long)curr->pid);
            display_message(buf);
        }
        curr = curr->next;
    }
}

void free_all_processes(void) {
    ProcessNode *curr = process_list_head;
    while (curr != NULL) {
        ProcessNode *temp = curr;
        curr = curr->next;
        free(temp->cmd_name);
        free(temp->job_string);
        free(temp);
    }
    process_list_head = NULL;
}

int has_background_jobs(void) {
    ProcessNode *curr = process_list_head;
    while (curr != NULL) {
        if (curr->job_id > 0) return 1;
        curr = curr->next;
    }
    return 0;
}