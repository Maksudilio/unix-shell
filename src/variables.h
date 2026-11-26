#ifndef __VARIABLES_H__
#define __VARIABLES_H__

// Adds a variable to the list. If it exists, overwrite it.
void add_variable(char *key, char *value);

// Returns the value of a key, or "" if not found.
char *get_variable(char *key);

char *expand_token(char *token);

void free_all_variables(void);

#endif