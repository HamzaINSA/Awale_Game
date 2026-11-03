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
        case PERR_INVALID_USERNAME: return "invalid username";
        case PERR_LINE_TOO_LONG:    return "line too long";
        case PERR_MALFORMED:        return "malformed command";
        case PERR_WRONG_STATE:      return "command not allowed in your current state";
        case PERR_SERVER_FULL:      return "server full";
        default:                    return "error";
    }
}

void format_error(char *out, size_t size, int code)
{
    snprintf(out, size, "ERR %d %s", code, error_message(code));
}