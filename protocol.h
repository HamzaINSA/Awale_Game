#ifndef PROTOCOL_H
#define PROTOCOL_H

#include <stddef.h>

/* Text protocol helpers: PURE functions (no socket, no I/O), see PROTOCOL.md.
 * They only cut a line into words and build reply strings. */

#define MAX_USERNAME 16         /* PROTOCOL.md section 2 */
#define MAX_ARGS 8              /* size of the argv array used by the dispatcher */

/* error codes of PROTOCOL.md section 6 (the game codes 3xx live in awale.h) */
typedef enum {
    PERR_USERNAME_TAKEN   = 101,
    PERR_INVALID_USERNAME = 102,
    PERR_LINE_TOO_LONG    = 401,
    PERR_MALFORMED        = 402,
    PERR_WRONG_STATE      = 403,
    PERR_SERVER_FULL      = 501
} protocol_error_t;

/* Splits `line` (modified in place) into the verb and the rest of the line.
 * Leading spaces/tabs are skipped. Both pointers point INTO `line`.
 * *verb is "" if the line only contains blanks. */
void split_verb(char *line, char **verb, char **rest);

/* Splits `rest` into at most `max_args` arguments (separated by blanks), stored in argv.
 * If `free_text` is non-zero, the LAST argument (number max_args) keeps the rest of the
 * line verbatim, spaces included (for MSG, BIO ADD ...).
 * Returns the number of arguments, or -1 if there are more than max_args. */
int split_args(char *rest, int max_args, int free_text, char **argv);

/* 1 if `name` is a valid username (1..MAX_USERNAME chars among A-Z a-z 0-9 _ -), else 0. */
int is_valid_username(const char *name);

/* Writes "ERR <code> <message>" into out (truncated if it does not fit). */
void format_error(char *out, size_t size, int code);

#endif