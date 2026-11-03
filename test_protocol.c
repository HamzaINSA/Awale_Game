/* test_protocol.c - tests of protocol.c (pure functions: no network at all). */

#include <stdio.h>
#include <string.h>
#include "protocol.h"

static int checks = 0;
static int failures = 0;

static void check(const char *name, int condition)
{
    checks++;
    if (!condition) {
        failures++;
        printf("  FAIL: %s\n", name);
    }
}

static void test_split(void)
{
    printf("split_verb / split_args\n");
    char *verb, *rest, *argv[MAX_ARGS];

    char l1[] = "  login   alice  ";
    split_verb(l1, &verb, &rest);
    check("verb 'login' (leading blanks skipped)", strcmp(verb, "login") == 0);
    check("1 argument 'alice'", split_args(rest, 1, 0, argv) == 1 && strcmp(argv[0], "alice") == 0);

    char l2[] = "LIST";
    split_verb(l2, &verb, &rest);
    check("verb only: 0 arguments", strcmp(verb, "LIST") == 0 && split_args(rest, 0, 0, argv) == 0);

    char l3[] = "LIST extra";
    split_verb(l3, &verb, &rest);
    check("too many arguments: -1", split_args(rest, 0, 0, argv) == -1);

    char l4[] = "   ";
    split_verb(l4, &verb, &rest);
    check("only blanks: empty verb", *verb == '\0');

    char l5[] = "\tQUIT\t";
    split_verb(l5, &verb, &rest);
    check("tabs are blanks", strcmp(verb, "QUIT") == 0 && split_args(rest, 0, 0, argv) == 0);

    char l6[] = "MSG bob hello   big world  ";
    split_verb(l6, &verb, &rest);
    check("free text: 2 arguments", split_args(rest, 2, 1, argv) == 2);
    check("... first is the username", strcmp(argv[0], "bob") == 0);
    check("... last keeps the rest verbatim (inner spaces kept, trailing removed)",
          strcmp(argv[1], "hello   big world") == 0);

    char l7[] = "MSG bob";
    split_verb(l7, &verb, &rest);
    check("free text with fewer words than max: no error", split_args(rest, 2, 1, argv) == 1);

    char l8[] = "A b c d";
    split_verb(l8, &verb, &rest);
    check("3 words after the verb, max 2, no free text: -1", split_args(rest, 2, 0, argv) == -1);
}

static void test_username_and_errors(void)
{
    printf("is_valid_username / format_error\n");
    check("alice", is_valid_username("alice"));
    check("1 character", is_valid_username("a"));
    check("a-b_c9", is_valid_username("a-b_c9"));
    check("exactly 16 characters", is_valid_username("abcdefghijklmnop"));
    check("17 characters refused", !is_valid_username("abcdefghijklmnopq"));
    check("empty refused", !is_valid_username(""));
    check("space refused", !is_valid_username("bad name"));
    check("slash refused", !is_valid_username("a/b"));
    check("accent refused (ASCII only)", !is_valid_username("h\xc3\xa9ro"));
    check("colon refused (it separates name:state in LIST)", !is_valid_username("a:b"));

    char out[64];
    format_error(out, sizeof out, PERR_USERNAME_TAKEN);
    check("ERR 101 text", strcmp(out, "ERR 101 username already taken") == 0);
    format_error(out, sizeof out, PERR_WRONG_STATE);
    check("ERR 403 text", strcmp(out, "ERR 403 command not allowed in your current state") == 0);
    format_error(out, sizeof out, 999);
    check("unknown code: generic text", strcmp(out, "ERR 999 error") == 0);
    char tiny[8];
    format_error(tiny, sizeof tiny, PERR_USERNAME_TAKEN);
    check("small buffer: truncated but terminated", strlen(tiny) == 7);
}

int main(void)
{
    test_split();
    test_username_and_errors();
    printf("\n%d checks, %d failed: %s\n", checks, failures, failures ? "SOME TESTS FAIL" : "ALL TESTS PASS");
    return failures ? 1 : 0;
}