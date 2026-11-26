#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "variables.h"
#include "io_helpers.h"
#include <ctype.h>


typedef struct EnvNode {
    char *key;
    char *value;
    struct EnvNode *next;
} EnvNode;

static EnvNode *head = NULL;

// Helper to find a node
EnvNode *find_node(char *key) {
    EnvNode *curr = head;
    while (curr != NULL) {
        if (strcmp(curr->key, key) == 0) {
            return curr;
        }
        curr = curr->next;
    }
    return NULL;
}

void add_variable(char *key, char *value) {
    EnvNode *node = find_node(key);

    if (node != NULL) {
        // Variable exists: Update it
        free(node->value);
        node->value = strdup(value);
    } else {
        // Variable does not exist: Create new node
        EnvNode *new_node = malloc(sizeof(EnvNode));
        if (!new_node) {
            fprintf(stderr, "ERROR: Out of memory\n");
            return;
        }
        new_node->key = strdup(key);
        new_node->value = strdup(value);
        new_node->next = head;
        head = new_node;
    }
}

char *get_variable(char *key) {
    EnvNode *node = find_node(key);
    if (node != NULL) {
        return node->value;
    }
    return "";
}

char *expand_token(char *token) {
    if (token == NULL) return strdup("");
    
    if (strchr(token, '$') == NULL) {
        return strdup(token);
    }

    char buffer[MAX_STR_LEN + 1];
    size_t out = 0;

    for (size_t i = 0; token[i] != '\0' && out < MAX_STR_LEN; ) {
    if (token[i] != '$') {
        buffer[out++] = token[i++];
        continue;
    }

    i += 1; // Move past the '$'
    char var_name[MAX_STR_LEN + 1];
    size_t vn = 0;

    while (token[i] != '\0' && token[i] != '$' && 
          (isalnum((unsigned char)token[i]) || token[i] == '_') && 
          vn < MAX_STR_LEN) {
        var_name[vn++] = token[i++];
    }
    
    var_name[vn] = '\0';
    const char *val = get_variable(var_name);

    for (size_t k = 0; val[k] != '\0' && out < MAX_STR_LEN; k++) {
        buffer[out++] = val[k];
    }
}

    buffer[out] = '\0';
    return strdup(buffer);
}

void free_all_variables(void) {
    EnvNode *curr = head;
    while (curr != NULL) {
        EnvNode *temp = curr;
        curr = curr->next;
        free(temp->key);
        free(temp->value);
        free(temp);
    }
    head = NULL;
}