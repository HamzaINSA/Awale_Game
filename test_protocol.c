/* test_protocol.c - tests of protocol.c (pure functions: no network at all). */

#include <stdio.h>
#include <string.h>
#include "protocol.h"
#include "awale.h"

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

    char out[256];
    format_error(out, sizeof out, PERR_USERNAME_TAKEN);
    check("ERR 101 text", strcmp(out, "ERR 101 username already taken") == 0);
    format_error(out, sizeof out, PERR_WRONG_STATE);
    check("ERR 403 text", strcmp(out, "ERR 403 command not allowed in your current state") == 0);
    format_error(out, sizeof out, 999);
    check("unknown code: generic text", strcmp(out, "ERR 999 error") == 0);
    format_error(out, sizeof out, 206);
    check("ERR 206 text", strcmp(out, "ERR 206 no pending challenge") == 0 );
    char tiny[8];
    format_error(tiny, sizeof tiny, PERR_USERNAME_TAKEN);
    check("small buffer: truncated but terminated", strlen(tiny) == 7);
}

static void test_board(void)
{
    printf("format_board\n");
    char out[256];

    /* new game: 4 seeds everywhere, 0-0 */
    a_game g = creer_partie(0, 0);
    int ret = format_board(out, sizeof out, 1, g.plateau,
                           g.score_joueurs[0], g.score_joueurs[1], "bob");
    check("new game: returns 0", ret == 0);
    check("new game: exact line",
          strcmp(out, "EVT BOARD 1 4 4 4 4 4 4 4 4 4 4 4 4 0 0 bob") == 0);

    /* two-digit seeds, non-zero scores, game_id > 9 */
    int pits[12] = {0, 12, 3, 10, 0, 1, 15, 0, 2, 0, 9, 11};
    ret = format_board(out, sizeof out, 42, pits, 18, 7, "alice");
    check("advanced board: returns 0", ret == 0);
    check("advanced board: exact line",
          strcmp(out, "EVT BOARD 42 0 12 3 10 0 1 15 0 2 0 9 11 18 7 alice") == 0);

    /* buffer too small: error returned, string still terminated */
    char tiny[16];
    ret = format_board(tiny, sizeof tiny, 1, g.plateau, 0, 0, "bob");
    check("small buffer: returns -1", ret == -1);
    check("small buffer: still terminated", strlen(tiny) < sizeof tiny);

    /* size 0: nothing may be written */
    char guard[4] = "abc";
    ret = format_board(guard, 0, 1, g.plateau, 0, 0, "bob");
    check("size 0: returns -1", ret == -1);
    check("size 0: buffer untouched", strcmp(guard, "abc") == 0);
}

static void test_challenge_evt(){

    printf("format_challenge_evt\n");
    
    // exact line expected

    char out[256];
    int ret = format_challenge_evt(out, sizeof out, "Alice");
    check("line expected: EVT CHALLENGE Alice", strcmp(out, "EVT CHALLENGE Alice") == 0);
    check("return expected: ret = 0", ret == 0);


    // buffer too small

    char tiny[4];

    ret = format_challenge_evt(tiny, sizeof(tiny), "Alibaba");
    check("small buffer : returns -1", ret == -1);
    check("small buffer: still terminated", strlen(tiny) < sizeof(tiny));

    // nothing may be written

    char guard[4] = "abc";
    ret = format_challenge_evt(guard, 0, "alice");
    check("size 0: returns -1", ret == -1);
    check("size 0: buffer untouched", strcmp(guard, "abc") == 0);
}

static void test_refused_evt(void){

    printf("format_refused_evt\n");
    
    // exact line expected

    char out[256];
    int ret = format_refused_evt(out, sizeof out, "Alice");
    check("line expected: EVT REFUSED Alice", strcmp(out, "EVT REFUSED Alice") == 0);
    check("return expected: ret = 0", ret == 0);


    // buffer too small

    char tiny[4];

    ret = format_refused_evt(tiny, sizeof(tiny), "Alibaba");
    check("small buffer : returns -1", ret == -1);
    check("small buffer: still terminated", strlen(tiny) < sizeof(tiny));

    // nothing may be written

    char guard[4] = "abc";
    ret = format_refused_evt(guard, 0, "alice");
    check("size 0: returns -1", ret == -1);
    check("size 0: buffer untouched", strcmp(guard, "abc") == 0);



}


static void test_start(void){

    printf("format_start_evt\n");


    //evrything correct


    char out[256];
    int ret = format_start(out, sizeof(out), 1, "ALice", "Antoine", "Alice");
    check("expected output: ret = 0", ret == 0);
    check("return expected", strcmp(out, "EVT START 1 ALice Antoine Alice") == 0);


    // buffer too small


    char tiny[4];

    ret = format_start(tiny, sizeof(tiny), 1, "ALice", "Antoine", "Alice");
    check("small buffer : returns -1", ret == -1);
    check("small buffer: still terminated", strlen(tiny) < sizeof(tiny));

    // nothing may be written

    char guard[4] = "abc";
    ret = format_start(guard,0, 1, "ALice", "Antoine", "Alice");
    check("size 0: returns -1", ret == -1);
    check("size 0: buffer untouched", strcmp(guard, "abc") == 0);

    

}



static void test_over(void)
{
    printf("format_over\n");
    char out[256];

    int ret = format_over(out, sizeof out, 1, 25, 23, "WIN alice");
    check("WIN: returns 0", ret == 0);
    check("WIN: exact line", strcmp(out, "EVT OVER 1 25 23 WIN alice") == 0);

    ret = format_over(out, sizeof out, 12, 24, 24, "DRAW");
    check("DRAW: returns 0", ret == 0);
    check("DRAW: exact line", strcmp(out, "EVT OVER 12 24 24 DRAW") == 0);

    /* buffer too small: error returned, string still terminated */
    char tiny[8];
    ret = format_over(tiny, sizeof tiny, 1, 25, 23, "WIN alice");
    check("small buffer: returns -1", ret == -1);
    check("small buffer: still terminated", strlen(tiny) < sizeof tiny);

    /* size 0: nothing may be written */
    char guard[4] = "abc";
    ret = format_over(guard, 0, 1, 25, 23, "WIN alice");
    check("size 0: returns -1", ret == -1);
    check("size 0: buffer untouched", strcmp(guard, "abc") == 0);
}

static void test_msg(void)
{
    printf("is_valid_text / format_msg_evt\n");
    char big[MAX_TEXT + 2];

    check("text: 'hello'", is_valid_text("hello"));
    check("text: inner spaces kept", is_valid_text("hello   big world"));
    check("text: 1 character", is_valid_text("a"));
    check("text: empty refused", !is_valid_text(""));
    memset(big, 'x', MAX_TEXT); big[MAX_TEXT] = '\0';
    check("text: exactly 400 characters", is_valid_text(big));
    memset(big, 'x', MAX_TEXT + 1); big[MAX_TEXT + 1] = '\0';
    check("text: 401 characters refused", !is_valid_text(big));
    check("text: accent refused (ASCII only)", !is_valid_text("h\xc3\xa9llo"));
    check("text: control character (tab) refused", !is_valid_text("a\tb"));
    check("text: '~' (0x7E) accepted, DEL (0x7F) refused", is_valid_text("~") && !is_valid_text("\x7f"));

    char out[512];
    int ret = format_msg_evt(out, sizeof out, "alice", "hello, want a game ?");
    check("msg evt: returns 0", ret == 0);
    check("msg evt: exact line", strcmp(out, "EVT MSG alice hello, want a game ?") == 0);

    char tiny[8];
    ret = format_msg_evt(tiny, sizeof tiny, "alice", "hello, want a game ?");
    check("msg evt small buffer: returns -1", ret == -1);
    check("msg evt small buffer: still terminated", strlen(tiny) < sizeof tiny);

    char guard[4] = "abc";
    ret = format_msg_evt(guard, 0, "alice", "hi");
    check("msg evt size 0: returns -1", ret == -1);
    check("msg evt size 0: buffer untouched", strcmp(guard, "abc") == 0);

    format_error(out, sizeof out, PERR_NO_SUCH_GAME);
    check("ERR 207 text", strcmp(out, "ERR 207 no such game") == 0);
    format_error(out, sizeof out, PERR_NOT_WATCHING);
    check("ERR 208 text", strcmp(out, "ERR 208 not watching any game") == 0);
    format_error(out, sizeof out, PERR_INVALID_ARGUMENT);
    check("ERR 404 text", strcmp(out, "ERR 404 invalid argument") == 0);
}

static void test_bio(void)
{
    printf("is_valid_bio_line / format_bio\n");
    char big[MAX_BIO_LINE + 2];

    check("bio line: 'I like Awale'", is_valid_bio_line("I like Awale"));
    check("bio line: empty refused", !is_valid_bio_line(""));
    check("bio line: '|' refused", !is_valid_bio_line("a|b"));
    memset(big, 'x', MAX_BIO_LINE); big[MAX_BIO_LINE] = '\0';
    check("bio line: exactly 40 characters", is_valid_bio_line(big));
    memset(big, 'x', MAX_BIO_LINE + 1); big[MAX_BIO_LINE + 1] = '\0';
    check("bio line: 41 characters refused", !is_valid_bio_line(big));
    check("bio line: accent refused", !is_valid_bio_line("h\xc3\xa9"));
    check("bio line: tab refused", !is_valid_bio_line("a\tb"));

    char out[512];
    char lines[MAX_BIO_LINES][MAX_BIO_LINE + 1];

    check("format_bio 0 line: returns 0", format_bio(out, sizeof out, "bob", 0, lines) == 0);
    check("format_bio 0 line: exact", strcmp(out, "OK BIO bob 0") == 0);

    strcpy(lines[0], "Student at INSA");
    check("format_bio 1 line: exact", format_bio(out, sizeof out, "bob", 1, lines) == 0
          && strcmp(out, "OK BIO bob 1 Student at INSA") == 0);

    strcpy(lines[1], "Plays every day");
    check("format_bio 2 lines: exact", format_bio(out, sizeof out, "bob", 2, lines) == 0
          && strcmp(out, "OK BIO bob 2 Student at INSA|Plays every day") == 0);

    /* worst case: 10 lines of 40 characters, a 16-character name */
    for (int i = 0; i < MAX_BIO_LINES; i++) { memset(lines[i], 'a' + i, MAX_BIO_LINE); lines[i][MAX_BIO_LINE] = '\0'; }
    check("format_bio worst case fits in 512 bytes", format_bio(out, sizeof out, "abcdefghijklmnop", MAX_BIO_LINES, lines) == 0);
    check("... and is shorter than 512 bytes", strlen(out) < 512);

    char tiny[8];
    check("format_bio small buffer: -1", format_bio(tiny, sizeof tiny, "bob", 2, lines) == -1);
    check("... still terminated", strlen(tiny) < sizeof tiny);
    char guard[4] = "abc";
    check("format_bio size 0: -1 and untouched", format_bio(guard, 0, "bob", 1, lines) == -1 && strcmp(guard, "abc") == 0);

    format_error(out, sizeof out, PERR_BIO_FULL);
    check("ERR 105 text", strcmp(out, "ERR 105 bio is full") == 0);
}

static void test_friends(void)
{
    printf("format_friends\n");
    char out[512];
    char names[MAX_FRIENDS][MAX_USERNAME + 1];

    check("0 friend", format_friends(out, sizeof out, 0, names) == 0 && strcmp(out, "OK FRIEND 0") == 0);
    strcpy(names[0], "bob");
    check("1 friend", format_friends(out, sizeof out, 1, names) == 0 && strcmp(out, "OK FRIEND 1 bob") == 0);
    strcpy(names[1], "carol");
    check("2 friends", format_friends(out, sizeof out, 2, names) == 0 && strcmp(out, "OK FRIEND 2 bob carol") == 0);

    for (int i = 0; i < MAX_FRIENDS; i++) memset(names[i], 'a' + i, MAX_USERNAME), names[i][MAX_USERNAME] = '\0';
    check("worst case: 10 names of 16 characters fit in one line",
          format_friends(out, sizeof out, MAX_FRIENDS, names) == 0 && strlen(out) < 512);

    char tiny[8];
    check("small buffer: -1", format_friends(tiny, sizeof tiny, 2, names) == -1);
    check("... still terminated", strlen(tiny) < sizeof tiny);
    char guard[4] = "abc";
    check("size 0: -1 and untouched", format_friends(guard, 0, 1, names) == -1 && strcmp(guard, "abc") == 0);

    format_error(out, sizeof out, PERR_FRIENDS_FULL);
    check("ERR 106 text", strcmp(out, "ERR 106 friend list is full") == 0);
}

int main(void)
{
    test_split();
    test_username_and_errors();
    test_board();
    test_challenge_evt();
    test_refused_evt();
    test_start();
    test_over();
    test_msg();
    test_bio();
    test_friends();
    printf("\n%d checks, %d failed: %s\n", checks, failures, failures ? "SOME TESTS FAIL" : "ALL TESTS PASS");
    return failures ? 1 : 0;
}