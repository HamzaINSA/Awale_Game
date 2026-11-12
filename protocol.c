#include <stdio.h>
#include <string.h>
#include "protocol.h"

static int is_blank(char c)
{
    return c == ' ' || c == '\t';
}

void split_verb(char *line, char **verb, char **rest)
{
    char *p = line;

    while (is_blank(*p)) p++;
    *verb = p;
    while (*p != '\0' && !is_blank(*p)) p++;
    if (*p != '\0') {
        *p = '\0';                          /* ends the verb */
        p++;
    }
    *rest = p;
}

int split_args(char *rest, int max_args, int free_text, char **argv)
{
    int argc = 0;
    char *p = rest;

    for (;;) {
        while (is_blank(*p)) p++;
        if (*p == '\0') break;
        if (argc == max_args) return -1;                /* one word too many */

        argv[argc++] = p;

        if (free_text && argc == max_args) {            /* the last argument takes the rest */
            size_t len = strlen(p);
            while (len > 0 && is_blank(p[len - 1])) p[--len] = '\0';   /* trailing blanks */
            break;
        }

        while (*p != '\0' && !is_blank(*p)) p++;
        if (*p != '\0') {
            *p = '\0';                                  /* ends this argument */
            p++;
        }
    }
    return argc;
}

int is_valid_username(const char *name)
{
    size_t len = strlen(name);

    if (len < 1 || len > MAX_USERNAME) return 0;
    for (size_t i = 0; i < len; i++) {
        char c = name[i];
        int ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
              || (c >= '0' && c <= '9') || c == '_' || c == '-';
        if (!ok) return 0;
    }
    return 1;
}

static const char *error_message(int code)
{
    switch (code) {
        case PERR_USERNAME_TAKEN:   return "username already taken";
        case PERR_BIO_FULL:         return "bio is full";
        case PERR_FRIENDS_FULL:     return "friend list is full";
        case PERR_INVALID_USERNAME: return "invalid username";
        case PERR_LINE_TOO_LONG:    return "line too long";
        case PERR_MALFORMED:        return "malformed command";
        case PERR_WRONG_STATE:      return "command not allowed in your current state";
        case PERR_INVALID_ARGUMENT: return "invalid argument";
        case PERR_SERVER_FULL:      return "server full";
        case PERR_NO_SUCH_USER:     return "no such user";
        case PERR_CANNOT_CHALLENGE_YOURSELF: return "cannot challenge yourself";
        case PERR_TARGET_IN_GAME:   return "target is already in a game";
        case PERR_ALREADY_PENDING_CHALLENGE: return "you already have a pending challenge";
        case PERR_TARGET_ALREADY_PENDING_CHALLENGE: return "target already has a pending challenge";
        case PERR_NOT_YOUR_TURN: return "not your turn";
        case PERR_PIT_OUT_OF_RANGE: return "pit out of range (1-12)";
        case PERR_PIT_NOT_YOURS: return "this pit is not yours";
        case PERR_PIT_EMPTY: return "pit is empty";
        case PERR_ILLEGAL_MOVE: return "illegal move (would starve the opponent)";
        case PERR_NOT_IN_GAME: return "you are not in a game";
        case PERR_NO_PENDING_CHALLENGE: return "no pending challenge";
        case PERR_NO_SUCH_GAME:     return "no such game";
        case PERR_NOT_WATCHING:     return "not watching any game";
        default:                    return "error";
    }
}

void format_error(char *out, size_t size, int code)
{
    snprintf(out, size, "ERR %d %s", code, error_message(code));
}

int format_board(char *out, size_t size, int game_id,const int pits[12], int score1, int score2, const char *turn_name){

    size_t pos = 0;
    
    // 1. Debut de la ligne
    int n = snprintf(out + pos, size - pos, "EVT BOARD %d", game_id);
    if (n < 0 || (size_t)n >= size - pos)  return -1;
    pos += n;

    // 2. les 12 cases

    for (int i = 0; i < 12; i++) {

        n = snprintf(out + pos, size - pos, " %d", pits[i]);
        if (n < 0 || (size_t)n >= size - pos)  return -1;
        pos += n;
    }

    // 3. les scores et les nom du joueur dont c est le tour
    n = snprintf(out + pos, size - pos, " %d %d %s", score1, score2, turn_name);
    if (n < 0 || (size_t)n >= size - pos)  return -1;
    pos += n;

    // tout a tenu 
    return 0;
    


}


int format_challenge_evt(char *out, size_t size, const char *name){

    int n = snprintf(out, size, "EVT CHALLENGE %s", name);
    
    if ( n < 0 || (size_t)n >= size) return -1;

    return 0;

}


int format_refused_evt(char *out, size_t size, const char *name){

    int n = snprintf(out, size, "EVT REFUSED %s", name);

    if (n < 0 || (size_t)n >= size) return -1;

    return 0;
} 


int format_start(char *out, size_t size, int game_id, const char *name1, const char * name2, const char * first_player){ 


    int n = snprintf(out, size, "EVT START %d %s %s %s", game_id, name1, name2, first_player);

    if ( n < 0 || (size_t)n >= size) return -1;

    return 0;

}



int format_over(char *out, size_t size, int game_id, int score1, int score2, const char *result)
{
    int n = snprintf(out, size, "EVT OVER %d %d %d %s", game_id, score1, score2, result);

    if (n < 0 || (size_t)n >= size) return -1;

    return 0;
}

int is_valid_text(const char *s)
{
    size_t len = 0;

    for (; s[len] != '\0'; len++) {
        unsigned char ch = (unsigned char) s[len];
        if (ch < 0x20 || ch > 0x7E) return 0;
        if (len >= MAX_TEXT) return 0;
    }
    return len >= 1;
}

int format_msg_evt(char *out, size_t size, const char *from, const char *text)
{
    int n = snprintf(out, size, "EVT MSG %s %s", from, text);

    if (n < 0 || (size_t)n >= size) return -1;

    return 0;
}

int is_valid_bio_line(const char *s)
{
    size_t len = 0;

    for (; s[len] != '\0'; len++) {
        unsigned char ch = (unsigned char) s[len];
        if (ch < 0x20 || ch > 0x7E || ch == '|') return 0;
        if (len >= MAX_BIO_LINE) return 0;
    }
    return len >= 1;
}

int format_bio(char *out, size_t size, const char *name, int n, const char lines[][MAX_BIO_LINE + 1])
{
    int len = snprintf(out, size, "OK BIO %s %d", name, n);
    if (len < 0 || (size_t) len >= size) return -1;
    size_t pos = (size_t) len;

    for (int i = 0; i < n; i++) {
        len = snprintf(out + pos, size - pos, "%c%s", i == 0 ? ' ' : '|', lines[i]);
        if (len < 0 || (size_t) len >= size - pos) return -1;
        pos += (size_t) len;
    }
    return 0;
}

int format_friends(char *out, size_t size, int n, const char names[][MAX_USERNAME + 1])
{
    int len = snprintf(out, size, "OK FRIEND %d", n);
    if (len < 0 || (size_t) len >= size) return -1;
    size_t pos = (size_t) len;

    for (int i = 0; i < n; i++) {
        len = snprintf(out + pos, size - pos, " %s", names[i]);
        if (len < 0 || (size_t) len >= size - pos) return -1;
        pos += (size_t) len;
    }
    return 0;
}
