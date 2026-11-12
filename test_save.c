/* test_save.c - tests of save.c (file format, parsing, replay). Files go to a temporary directory. */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "awale.h"
#include "save.h"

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

/* Plays a whole game with a deterministic bot (first legal pit of the player's six, starting at a
 * rotating offset) and returns it as a saved_game_t, built independently of save.c.
 * rot = 0 loops forever (22-22 until MAX_MOVES): the rules have no repetition rule, so the tests use
 * rot 1..3, which end. */
static saved_game_t play_game(int first, int rot)
{
    saved_game_t sg;
    memset(&sg, 0, sizeof sg);
    sg.game_id = 7;
    strcpy(sg.player1, "alice");
    strcpy(sg.player2, "bob");
    sg.first = first;

    a_game g = creer_partie(first, 0);
    while (g.statut == EN_COURS && sg.nb_moves < MAX_MOVES) {
        int base = g.tour * 6, played = 0;
        for (int k = 0; k < 6 && !played; k++) {
            int pit = base + (k + rot + sg.nb_moves) % 6;
            if (jouer_coup(&g, g.tour, pit) == COUP_OK) {
                sg.moves[sg.nb_moves++] = pit + 1;
                played = 1;
            }
        }
        if (!played) break;
    }
    sg.score1 = g.score_joueurs[0];
    sg.score2 = g.score_joueurs[1];
    if (g.statut == GAGNANT_0)      strcpy(sg.result, "WIN alice");
    else if (g.statut == GAGNANT_1) strcpy(sg.result, "WIN bob");
    else                            strcpy(sg.result, "DRAW");
    return sg;
}

static void test_format_parse(void)
{
    printf("save_format / save_parse\n");
    saved_game_t sg, back;
    char text[SAVE_TEXT_SIZE];

    memset(&sg, 0, sizeof sg);
    sg.game_id = 3;
    strcpy(sg.player1, "alice");
    strcpy(sg.player2, "bob");
    sg.first = 1;
    sg.nb_moves = 3;
    sg.moves[0] = 8; sg.moves[1] = 3; sg.moves[2] = 12;
    sg.score1 = 26; sg.score2 = 5;
    strcpy(sg.result, "WIN alice");

    check("format: returns 0", save_format(&sg, text, sizeof text) == 0);
    check("format: exact text",
          strcmp(text, "AWALE-SAVE 1\ngame 3\nplayer1 alice\nplayer2 bob\nfirst 1\nmoves 8 3 12\nscore 26 5\nresult WIN alice\n") == 0);

    check("parse: accepts it", save_parse(text, &back) == 0);
    check("parse: same game id, players, first",
          back.game_id == 3 && strcmp(back.player1, "alice") == 0 && strcmp(back.player2, "bob") == 0 && back.first == 1);
    check("parse: same moves", back.nb_moves == 3 && back.moves[0] == 8 && back.moves[1] == 3 && back.moves[2] == 12);
    check("parse: same scores and result", back.score1 == 26 && back.score2 == 5 && strcmp(back.result, "WIN alice") == 0);

    sg.nb_moves = 0;
    save_format(&sg, text, sizeof text);
    check("a game without move: written 'moves' alone", strstr(text, "\nmoves\nscore") != NULL);
    check("... and read back", save_parse(text, &back) == 0 && back.nb_moves == 0);

    char tiny[16];
    check("format: buffer too small -> -1", save_format(&sg, tiny, sizeof tiny) == -1);
    sg.nb_moves = MAX_MOVES + 1;
    check("format: too many moves -> -1", save_format(&sg, text, sizeof text) == -1);

    saved_game_t full = play_game(0, 1);
    check("a whole game: format + parse round trip",
          save_format(&full, text, sizeof text) == 0 && save_parse(text, &back) == 0
          && back.nb_moves == full.nb_moves && memcmp(back.moves, full.moves, sizeof(int) * (size_t) full.nb_moves) == 0);
}

static void test_parse_errors(void)
{
    printf("save_parse: invalid files\n");
    saved_game_t sg;
    const char *good = "AWALE-SAVE 1\ngame 3\nplayer1 alice\nplayer2 bob\nfirst 0\nmoves 8 3\nscore 26 5\nresult WIN alice\n";

    check("reference file is valid", save_parse(good, &sg) == 0);
    check("empty file", save_parse("", &sg) == -1);
    check("wrong header", save_parse("AWALE-SAVE 2\ngame 3\nplayer1 alice\nplayer2 bob\nfirst 0\nmoves 8\nscore 1 0\nresult WIN alice\n", &sg) == -1);
    check("truncated (no result)", save_parse("AWALE-SAVE 1\ngame 3\nplayer1 alice\nplayer2 bob\nfirst 0\nmoves 8 3\nscore 26 5\n", &sg) == -1);
    check("pit 0", save_parse("AWALE-SAVE 1\ngame 3\nplayer1 alice\nplayer2 bob\nfirst 0\nmoves 0\nscore 1 0\nresult WIN alice\n", &sg) == -1);
    check("pit 13", save_parse("AWALE-SAVE 1\ngame 3\nplayer1 alice\nplayer2 bob\nfirst 0\nmoves 13\nscore 1 0\nresult WIN alice\n", &sg) == -1);
    check("pit 'x'", save_parse("AWALE-SAVE 1\ngame 3\nplayer1 alice\nplayer2 bob\nfirst 0\nmoves 8 x\nscore 1 0\nresult WIN alice\n", &sg) == -1);
    check("first 2", save_parse("AWALE-SAVE 1\ngame 3\nplayer1 alice\nplayer2 bob\nfirst 2\nmoves 8\nscore 1 0\nresult WIN alice\n", &sg) == -1);
    check("invalid username", save_parse("AWALE-SAVE 1\ngame 3\nplayer1 al ice\nplayer2 bob\nfirst 0\nmoves 8\nscore 1 0\nresult DRAW\n", &sg) == -1);
    check("winner is not a player", save_parse("AWALE-SAVE 1\ngame 3\nplayer1 alice\nplayer2 bob\nfirst 0\nmoves 8\nscore 1 0\nresult WIN carol\n", &sg) == -1);
    check("unknown result", save_parse("AWALE-SAVE 1\ngame 3\nplayer1 alice\nplayer2 bob\nfirst 0\nmoves 8\nscore 1 0\nresult ABORT bob\n", &sg) == -1);
    check("lines in the wrong order", save_parse("AWALE-SAVE 1\nplayer1 alice\ngame 3\nplayer2 bob\nfirst 0\nmoves 8\nscore 1 0\nresult DRAW\n", &sg) == -1);
    check("garbage after the last line", save_parse("AWALE-SAVE 1\ngame 3\nplayer1 alice\nplayer2 bob\nfirst 0\nmoves 8\nscore 1 0\nresult DRAW\nmore\n", &sg) == -1);
    check("negative score", save_parse("AWALE-SAVE 1\ngame 3\nplayer1 alice\nplayer2 bob\nfirst 0\nmoves 8\nscore -1 0\nresult DRAW\n", &sg) == -1);

    char big[SAVE_TEXT_SIZE];
    int pos = snprintf(big, sizeof big, "AWALE-SAVE 1\ngame 3\nplayer1 alice\nplayer2 bob\nfirst 0\nmoves");
    for (int i = 0; i < MAX_MOVES + 1; i++) pos += snprintf(big + pos, sizeof big - (size_t) pos, " 1");
    snprintf(big + pos, sizeof big - (size_t) pos, "\nscore 1 0\nresult DRAW\n");
    check("more than MAX_MOVES moves", save_parse(big, &sg) == -1);
}

static void test_files(void)
{
    printf("save_write / save_read\n");
    char dir[] = "/tmp/awale_test_XXXXXX";
    char path[256], path2[256];
    saved_game_t sg = play_game(0, 1), back;

    if (mkdtemp(dir) == NULL) { perror("mkdtemp"); check("temporary directory", 0); return; }

    check("write in an existing directory", save_write(dir, &sg, path, sizeof path) == 0);
    check("the path is inside the directory", strncmp(path, dir, strlen(dir)) == 0 && strstr(path, "_7.txt") != NULL);
    check("read it back", save_read(path, &back) == 0 && back.nb_moves == sg.nb_moves && strcmp(back.result, sg.result) == 0);
    check("the same game written twice in the same second is refused (never overwrites)",
          save_write(dir, &sg, path2, sizeof path2) == -1 || strcmp(path, path2) != 0);

    char sub[300];
    snprintf(sub, sizeof sub, "%s/new_dir", dir);
    check("write in a directory that does not exist yet", save_write(sub, &sg, path2, sizeof path2) == 0 && access(path2, F_OK) == 0);
    check("read a missing file -> -1", save_read("/tmp/awale_no_such_file.txt", &back) == -1);

    FILE *f = fopen(path, "w");
    fputs("hello\n", f);
    fclose(f);
    check("read a file that is not a save -> -1", save_read(path, &back) == -1);

    remove(path);
    remove(path2);
    rmdir(sub);
    rmdir(dir);
}

static void test_replay(void)
{
    printf("save_replay\n");
    char buf[200000];
    int ok_all = 1;

    for (int first = 0; first < 2; first++) {
        for (int rot = 1; rot < 4; rot++) {       /* rot 0 never ends: see the comment of play_game */
            saved_game_t sg = play_game(first, rot);
            FILE *out = fmemopen(buf, sizeof buf, "w");
            int ret = save_replay(&sg, out, NULL);
            fclose(out);
            if (ret != 0 || strstr(buf, "End of the game") == NULL) ok_all = 0;
        }
    }
    check("6 whole games (both starters) replay without any complaint", ok_all);

    saved_game_t sg = play_game(0, 1);
    FILE *out = fmemopen(buf, sizeof buf, "w");
    save_replay(&sg, out, NULL);
    fclose(out);
    check("the replay shows a board and the move", strstr(buf, "--- move 1/") != NULL && strstr(buf, "12   11   10") != NULL);
    check("the replay says who plays", strstr(buf, "alice plays pit") != NULL);

    /* corruptions */
    saved_game_t bad = sg;
    bad.score1 += 1;
    out = fmemopen(buf, sizeof buf, "w");
    check("wrong final score -> -1", save_replay(&bad, out, NULL) == -1);
    fclose(out);

    bad = sg;
    bad.moves[0] = (bad.moves[0] <= 6) ? 7 : 1;           /* a pit of the other player */
    out = fmemopen(buf, sizeof buf, "w");
    check("illegal move -> -1", save_replay(&bad, out, NULL) == -1);
    fclose(out);
    check("... and the message names the move", strstr(buf, "move 1 ") != NULL || strstr(buf, "Corrupted") != NULL);

    bad = sg;
    strcpy(bad.result, strcmp(sg.result, "WIN alice") == 0 ? "WIN bob" : "WIN alice");
    out = fmemopen(buf, sizeof buf, "w");
    check("wrong winner -> -1", save_replay(&bad, out, NULL) == -1);
    fclose(out);

    bad = sg;
    bad.nb_moves = sg.nb_moves - 1;                       /* the last move is missing: not finished */
    out = fmemopen(buf, sizeof buf, "w");
    check("game not finished after the last move -> -1", save_replay(&bad, out, NULL) == -1);
    fclose(out);

    /* waiting for Enter: one line is read after each board but the last */
    FILE *in = fmemopen((char *) "\n\n\n", 3, "r");
    out = fmemopen(buf, sizeof buf, "w");
    check("with an input: still consistent", save_replay(&sg, out, in) == 0);
    fclose(out);
    fclose(in);
    check("... asks for Enter", strstr(buf, "Enter = next move") != NULL);
}

int main(void)
{
    test_format_parse();
    test_parse_errors();
    test_files();
    test_replay();
    printf("\n%d checks, %d failed: %s\n", checks, failures, failures ? "SOME TESTS FAIL" : "ALL TESTS PASS");
    return failures ? 1 : 0;
}
