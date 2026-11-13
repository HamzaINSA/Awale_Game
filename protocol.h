#ifndef PROTOCOL_H
#define PROTOCOL_H

#include <stddef.h>

/* Text protocol helpers: pure functions (no socket, no I/O), see protocol.md.
 * They cut a line into words and build reply strings. */

#define MAX_USERNAME 16         /* protocol.md section 2 */
#define MAX_TEXT 400            /* free text (MSG, BIO): 1 to 400 characters */
#define MAX_BIO_LINES 10        /* a bio has at most 10 lines... */
#define MAX_BIO_LINE 40         /* ...of 1 to 40 characters, so BIO GET fits in one 512-byte line */
#define MAX_FRIENDS 10          /* friend list size */
#define MAX_ARGS 8              /* size of argv in the dispatcher */

/* error codes from protocol.md section 6 (the 3xx game codes are in awale.h) */
typedef enum {
    PERR_USERNAME_TAKEN   = 101,
    PERR_BIO_FULL         = 105,
    PERR_FRIENDS_FULL     = 106,
    PERR_INVALID_USERNAME = 102,
    PERR_NO_SUCH_USER = 201,
    PERR_CANNOT_CHALLENGE_YOURSELF = 202,
    PERR_TARGET_IN_GAME = 203,
    PERR_ALREADY_PENDING_CHALLENGE = 204,
    PERR_TARGET_ALREADY_PENDING_CHALLENGE = 205,
    PERR_NO_PENDING_CHALLENGE = 206,
    PERR_NO_SUCH_GAME = 207,
    PERR_NOT_WATCHING = 208,
    PERR_NOT_YOUR_TURN = 301,
    PERR_PIT_OUT_OF_RANGE = 302,
    PERR_PIT_NOT_YOURS = 303,
    PERR_PIT_EMPTY = 304,
    PERR_ILLEGAL_MOVE = 305,
    PERR_NOT_IN_GAME = 306,
    PERR_LINE_TOO_LONG    = 401,
    PERR_MALFORMED        = 402,
    PERR_WRONG_STATE      = 403,
    PERR_INVALID_ARGUMENT = 404,
    PERR_SERVER_FULL      = 501
} protocol_error_t;

/* Splits `line` (modified in place) into the verb and the rest.
 * Leading blanks are skipped. Both pointers point inside `line`.
 * *verb is "" if the line is only blanks. */
void split_verb(char *line, char **verb, char **rest);

/* Splits `rest` into at most `max_args` arguments (separated by blanks) stored in argv.
 * If `free_text` is set, the last argument (number max_args) keeps the rest of the
 * line as it is, spaces included (MSG, BIO ADD).
 * Returns the number of arguments, or -1 if there are more than max_args. */
int split_args(char *rest, int max_args, int free_text, char **argv);

/* 1 if `name` is a valid username (1 to MAX_USERNAME chars from A-Z a-z 0-9 _ -), else 0 */
int is_valid_username(const char *name);

/* Writes "ERR <code> <message>" into out (cut if too long) */
void format_error(char *out, size_t size, int code);

/* Writes "EVT BOARD ..." into out */
int format_board(char *out, size_t size, int game_id,const int pits[12], int score1, int score2, const char *turn_name);

/* Writes "EVT CHALLENGE <from>" into out */
int  format_challenge_evt(char *out, size_t size, const char *name);

/* Writes "EVT REFUSED <username>" into out */
int format_refused_evt(char *out, size_t size, const char *name);

/* Writes "EVT START <game_id> <player1> <player2> <first_player>" into out */
int format_start(char *out, size_t size, int game_id, const char *name1, const char *name2, const char *first_player);

/* Writes "EVT OVER <game_id> <score1> <score2> <result>" into out.
 * `result` comes from the caller: "WIN <name>", "DRAW" or "ABORT <name>".
 * Returns 0, or -1 if it does not fit (out stays terminated unless size is 0). */
int format_over(char *out, size_t size, int game_id, int score1, int score2, const char *result);
/* 1 if `s` is a valid free text (1 to MAX_TEXT printable ASCII characters), else 0 */
int is_valid_text(const char *s);

/* Writes "EVT MSG <from> <text>" into out. Returns 0, or -1 if it does not fit
 * (out stays terminated unless size is 0). */
int format_msg_evt(char *out, size_t size, const char *from, const char *text);

/* 1 if `s` is a valid bio line (1 to MAX_BIO_LINE printable ASCII characters, no '|'), else 0 */
int is_valid_bio_line(const char *s);

/* Writes "OK BIO <name> <n> <line1>|<line2>|..." into out ("OK BIO <name> 0" if n is 0).
 * Returns 0, or -1 if it does not fit (out stays terminated unless size is 0). */
int format_bio(char *out, size_t size, const char *name, int n, const char lines[][MAX_BIO_LINE + 1]);

/* Writes "OK FRIEND <n> <name1> <name2> ..." into out ("OK FRIEND 0" if n is 0).
 * Same return values as above. */
int format_friends(char *out, size_t size, int n, const char names[][MAX_USERNAME + 1]);

#endif