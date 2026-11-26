#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <stdio.h>
#include <errno.h>

#include "io_helpers.h"


// ===== Output helpers =====

/* Prereq: str is a NULL terminated string
 */
void display_message(char *str) {
    write(STDOUT_FILENO, str, strnlen(str, MAX_STR_LEN));
}


/* Prereq: pre_str, str are NULL terminated string
 */
void display_error(char *pre_str, char *str) {
    write(STDERR_FILENO, pre_str, strnlen(pre_str, MAX_STR_LEN));
    write(STDERR_FILENO, str, strnlen(str, MAX_STR_LEN));
    write(STDERR_FILENO, "\n", 1);
}


// ===== Input tokenizing =====

/* Prereq: in_ptr points to a character buffer of size > MAX_STR_LEN
 * Return: number of bytes read
 */

 // The following block of code was inspired by Gemini(lines 34 to 61) in order to tackle the TIMEOUT issue. 
 // 10+ prompts were use to analyze and develop the code below. Impossible to show the exact prompts. 
ssize_t get_input(char *in_ptr) {
    size_t bytes_read = 0;
    char c;
    while (bytes_read < MAX_STR_LEN + 1) {
        ssize_t ret = read(STDIN_FILENO, &c, 1);
        if (ret == 0) {
            if (bytes_read == 0) return 0;
            break;
        }
        if (ret < 0) {
            if (errno == EINTR) return -2; // Interrupted by Ctrl+C
            return -1;
        }
        in_ptr[bytes_read++] = c;
        if (c == '\n') break;
    }
    
    // If we read > 128 chars and the last wasn't a newline, it's too long
    if (bytes_read > MAX_STR_LEN && in_ptr[bytes_read - 1] != '\n') {
        write(STDERR_FILENO, "ERROR: input line too long\n", 27);
        // Flush the rest of the junk line to prevent hangs
        while (read(STDIN_FILENO, &c, 1) == 1 && c != '\n');
        return -1;
    }
    
    in_ptr[bytes_read] = '\0';
    return bytes_read;
}

/* Prereq: in_ptr is a string, tokens is of size >= len(in_ptr)
 * Warning: in_ptr is modified
 * Return: number of tokens.
 */
ssize_t tokenize_input(char *in_ptr, char **tokens) {
    char *curr_ptr = strtok(in_ptr, DELIMITERS);
    size_t token_count = 0;

    while (curr_ptr != NULL) {
        tokens[token_count] = curr_ptr;
        token_count++;
        curr_ptr = strtok(NULL, DELIMITERS);
    }
    tokens[token_count] = NULL;
    return token_count;
}
