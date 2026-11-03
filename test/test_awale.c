/* test_awale.c - unit tests for the Awale engine (awale.c / awale.h).
 * No network code: it only uses the engine.
 *
 *   ./test_awale            fast run (a few seconds at most)
 *   ./test_awale --long     also plays 20000 random games and checks the
 *                           feeding rule on ~19 million positions
 *
 * Expected values were computed by hand BEFORE running the code.
 * Pits are numbered 0..11 (array indices). Player 0 owns 0..5, player 1 owns 6..11.
 */

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "awale.h"

#define MAX_MOVES 5000          /* safety cap: a game longer than this is "endless" */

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

/* ---------------------------------------------------------------- helpers */

/* a game with an empty board: used to build positions by hand */
static a_game empty_game(int turn)
{
    a_game g;
    memset(&g, 0, sizeof g);
    g.tour = turn;
    g.statut = EN_COURS;
    return g;
}

/* seeds on the board + both scores: always 48 in a real game */
static int seeds_total(const a_game *g)
{
    int total = g->score_joueurs[0] + g->score_joueurs[1];
    for (int k = 0; k < NOMBRE_CASE; k++) total += g->plateau[k];
    return total;
}

static int board_is(const a_game *g, const int expected[NOMBRE_CASE])
{
    return memcmp(g->plateau, expected, sizeof(int) * NOMBRE_CASE) == 0;
}

/* reflection that keeps pit ownership and reverses the sowing direction:
 * a game with sens = 1 must be the exact mirror image of a game with sens = 0 */
static int mirror(int pit)
{
    return (5 - pit + NOMBRE_CASE) % NOMBRE_CASE;
}

/* independent oracle: really sow the seeds of `pit` and tell whether one of
 * them lands in the opponent's row (used to check the feeding rule) */
static int simulate_feeds(const a_game *g, int player, int pit)
{
    int seeds = g->plateau[pit];
    int i = pit;
    int fed = 0;
    int first = (player == 0) ? 6 : 0;      /* first pit of the opponent's row */

    while (seeds > 0) {
        i = (g->sens == 0) ? (i + 1) % NOMBRE_CASE : (i + NOMBRE_CASE - 1) % NOMBRE_CASE;
        if (i == pit) continue;             /* the starting pit is skipped */
        if (i >= first && i < first + 6) fed = 1;
        seeds--;
    }
    return fed;
}

/* tiny deterministic random generator, so that every machine plays the same games */
static unsigned rng_state;
static unsigned rng_next(void)
{
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 17;
    rng_state ^= rng_state << 5;
    return rng_state;
}

/* ------------------------------------------------------------------ tests */

static void test_new_game(void)
{
    printf("creer_partie\n");
    a_game g = creer_partie(1, 0);
    int all_four = 1;

    for (int k = 0; k < NOMBRE_CASE; k++) {
        if (g.plateau[k] != 4) all_four = 0;
    }
    check("12 pits hold 4 seeds", all_four);
    check("scores are 0", g.score_joueurs[0] == 0 && g.score_joueurs[1] == 0);
    check("starting player is kept", g.tour == 1);
    check("status is EN_COURS", g.statut == EN_COURS);
    check("sens 0 is kept", g.sens == 0);
    check("48 seeds in total", seeds_total(&g) == 48);
    check("sens 1 is kept", creer_partie(0, 1).sens == 1);
    check("starting player 0 is kept", creer_partie(0, 0).tour == 0);
}

static void test_error_codes(void)
{
    printf("tester_coup: one test per code\n");
    a_game g = creer_partie(0, 0);

    check("0   legal move on a new game", tester_coup(&g, 0, 2) == COUP_OK);
    check("0   pits 0 and 5 are legal", tester_coup(&g, 0, 0) == COUP_OK && tester_coup(&g, 0, 5) == COUP_OK);
    check("301 not your turn", tester_coup(&g, 1, 8) == ERR_PAS_TON_TOUR);
    check("301 is tested before the range", tester_coup(&g, 1, 99) == ERR_PAS_TON_TOUR);
    check("302 pit 15", tester_coup(&g, 0, 15) == ERR_CASE_HORS_LIMITES);
    check("302 pit 12", tester_coup(&g, 0, 12) == ERR_CASE_HORS_LIMITES);
    check("302 pit -1", tester_coup(&g, 0, -1) == ERR_CASE_HORS_LIMITES);
    check("302 INT_MIN and INT_MAX", tester_coup(&g, 0, INT_MIN) == ERR_CASE_HORS_LIMITES
                                  && tester_coup(&g, 0, INT_MAX) == ERR_CASE_HORS_LIMITES);
    check("303 pit 8 is not yours", tester_coup(&g, 0, 8) == ERR_CASE_PAS_A_TOI);
    check("303 pit 6 (border)", tester_coup(&g, 0, 6) == ERR_CASE_PAS_A_TOI);

    g.tour = 1;
    check("303 player 1 plays pit 5 (border)", tester_coup(&g, 1, 5) == ERR_CASE_PAS_A_TOI);
    check("0   player 1 plays pits 6 and 11", tester_coup(&g, 1, 6) == COUP_OK && tester_coup(&g, 1, 11) == COUP_OK);

    g = creer_partie(0, 0);
    g.plateau[2] = 0;
    check("304 empty pit", tester_coup(&g, 0, 2) == ERR_CASE_VIDE);

    g = creer_partie(0, 0);
    g.statut = GAGNANT_0;
    check("306 game over", tester_coup(&g, 0, 2) == ERR_PARTIE_TERMINEE);
    check("306 is tested first", tester_coup(&g, 1, 99) == ERR_PARTIE_TERMINEE);

    g = creer_partie(0, 0);
    a_game before = g;
    tester_coup(&g, 0, 2);
    check("tester_coup does not modify the game", memcmp(&g, &before, sizeof g) == 0);
}

static void test_feeding_rule(void)
{
    printf("tester_coup: 305, the opponent must be fed\n");
    a_game g = empty_game(0);

    g.plateau[0] = 1;
    check("305 opponent empty, pit 0 (1 seed) cannot reach him", tester_coup(&g, 0, 0) == ERR_COUP_ILLEGAL);
    g.plateau[5] = 1;
    check("0   pit 5 (1 seed) reaches pit 6", tester_coup(&g, 0, 5) == COUP_OK);
    g.plateau[1] = 5;
    check("0   pit 1 (5 seeds) reaches pit 6", tester_coup(&g, 0, 1) == COUP_OK);
    g.plateau[1] = 4;
    check("305 pit 1 (4 seeds) stops at pit 5", tester_coup(&g, 0, 1) == ERR_COUP_ILLEGAL);

    g = empty_game(1);
    g.plateau[6] = 1;
    check("305 player 1, pit 6 (1 seed)", tester_coup(&g, 1, 6) == ERR_COUP_ILLEGAL);
    g.plateau[11] = 1;
    check("0   player 1, pit 11 (1 seed) reaches pit 0", tester_coup(&g, 1, 11) == COUP_OK);

    g = empty_game(0);
    g.plateau[0] = 1;
    g.plateau[8] = 2;
    check("0   opponent NOT empty: any pit of yours is legal", tester_coup(&g, 0, 0) == COUP_OK);

    g = empty_game(0);
    g.sens = 1;
    g.plateau[1] = 3;                       /* sows 0, 11, 10: it does feed */
    check("0   sens 1: pit 1 (3 seeds) feeds", tester_coup(&g, 0, 1) == COUP_OK && coup_restant(&g, 0) == 0);
}

static void test_sowing_and_captures(void)
{
    printf("jouer_coup: sowing and captures\n");
    a_game g = creer_partie(0, 0);
    int expected1[12] = {4, 4, 0, 5, 5, 5, 5, 4, 4, 4, 4, 4};
    check("new game, pit 2: returns 0", jouer_coup(&g, 0, 2) == COUP_OK);
    check("new game, pit 2: board", board_is(&g, expected1));
    check("new game, pit 2: turn passes to 1, no score, 48 seeds", g.tour == 1 && seeds_total(&g) == 48);

    g = creer_partie(0, 0);
    a_game before = g;
    check("refused move returns its code", jouer_coup(&g, 0, 8) == ERR_CASE_PAS_A_TOI);
    check("refused move leaves the game untouched", memcmp(&g, &before, sizeof g) == 0);

    g = empty_game(0);
    g.plateau[4] = 2; g.plateau[6] = 1; g.plateau[9] = 5;
    int expected2[12] = {0, 0, 0, 0, 0, 1, 0, 0, 0, 5, 0, 0};
    jouer_coup(&g, 0, 4);
    check("capture of 2", board_is(&g, expected2) && g.score_joueurs[0] == 2);

    g = empty_game(0);
    g.plateau[0] = 8; g.plateau[6] = 1; g.plateau[7] = 2; g.plateau[8] = 1; g.plateau[9] = 5;
    int expected3[12] = {0, 1, 1, 1, 1, 1, 0, 0, 0, 5, 0, 0};
    jouer_coup(&g, 0, 0);
    check("chain 2,3,2 = 7 points, stops on own side", board_is(&g, expected3) && g.score_joueurs[0] == 7);

    g = empty_game(0);
    g.plateau[0] = 8; g.plateau[6] = 5; g.plateau[7] = 1; g.plateau[8] = 1; g.plateau[9] = 5;
    int expected4[12] = {0, 1, 1, 1, 1, 1, 6, 0, 0, 5, 0, 0};
    jouer_coup(&g, 0, 0);
    check("chain stops on a pit that is not 2 or 3", board_is(&g, expected4) && g.score_joueurs[0] == 4);

    g = empty_game(0);
    g.plateau[0] = 8; g.plateau[6] = 1; g.plateau[7] = 5; g.plateau[8] = 1; g.plateau[9] = 5;
    int expected5[12] = {0, 1, 1, 1, 1, 1, 2, 6, 0, 5, 0, 0};
    jouer_coup(&g, 0, 0);
    check("no capture across a gap", board_is(&g, expected5) && g.score_joueurs[0] == 2);

    g = empty_game(0);
    g.plateau[0] = 8; g.plateau[6] = 1; g.plateau[7] = 2; g.plateau[8] = 1;
    int expected6[12] = {0, 1, 1, 1, 1, 1, 2, 3, 2, 0, 0, 0};
    jouer_coup(&g, 0, 0);
    check("grand slam: nothing captured", board_is(&g, expected6) && g.score_joueurs[0] == 0);
    check("grand slam: the game goes on", g.statut == EN_COURS && g.tour == 1);

    g = empty_game(0);
    g.plateau[0] = 12;
    for (int k = 6; k < 12; k++) g.plateau[k] = 1;
    int expected7[12] = {0, 2, 1, 1, 1, 1, 2, 2, 2, 2, 2, 2};
    jouer_coup(&g, 0, 0);
    check("12 seeds: the starting pit is skipped", board_is(&g, expected7));

    g = empty_game(1);
    g.plateau[10] = 6; g.plateau[4] = 1; g.plateau[7] = 3;
    int expected8[12] = {1, 1, 1, 1, 0, 0, 0, 3, 0, 0, 0, 1};
    jouer_coup(&g, 1, 10);
    check("player 1 sows across 11 -> 0 and captures", board_is(&g, expected8) && g.score_joueurs[1] == 2);

    g = empty_game(1);
    for (int k = 0; k < 6; k++) g.plateau[k] = 1;
    g.plateau[11] = 6; g.plateau[8] = 4;
    int expected9[12] = {2, 2, 2, 2, 2, 2, 0, 0, 4, 0, 0, 0};
    jouer_coup(&g, 1, 11);
    check("chain reaching pit 0 (grand slam)", board_is(&g, expected9) && g.score_joueurs[1] == 0);
}

static void test_end_of_game(void)
{
    printf("jouer_coup: end of game\n");
    a_game g = empty_game(0);
    g.score_joueurs[0] = 22;
    g.plateau[4] = 2; g.plateau[6] = 2; g.plateau[9] = 5;
    jouer_coup(&g, 0, 4);
    check("reaching 25 points: GAGNANT_0", g.score_joueurs[0] == 25 && g.statut == GAGNANT_0);

    /* 25 points reached while 3 seeds remain: the win must not collect them */
    g = empty_game(0);
    g.score_joueurs[0] = 22;
    g.plateau[4] = 2; g.plateau[6] = 2; g.plateau[9] = 2;
    jouer_coup(&g, 0, 4);
    check("25 points: leftover seeds are NOT added afterwards",
          g.statut == GAGNANT_0 && g.score_joueurs[0] == 25 && g.score_joueurs[1] == 0
          && g.plateau[5] == 1 && g.plateau[9] == 2);

    g = empty_game(0);
    g.plateau[5] = 1;
    g.score_joueurs[0] = 10; g.score_joueurs[1] = 20;
    jouer_coup(&g, 0, 5);
    int empty[12] = {0};
    check("player to move cannot play: each side keeps its seeds",
          board_is(&g, empty) && g.score_joueurs[1] == 21 && g.statut == GAGNANT_1);

    g = empty_game(0);
    g.plateau[1] = 1; g.plateau[8] = 2;
    g.score_joueurs[0] = 10; g.score_joueurs[1] = 20;
    jouer_coup(&g, 0, 1);
    check("3 seeds or fewer: the game stops, board emptied, seeds kept by side",
          board_is(&g, empty) && g.score_joueurs[0] == 11 && g.score_joueurs[1] == 22 && g.statut == GAGNANT_1);
    check("3 seeds or fewer: seeds are conserved", seeds_total(&g) == 33);

    g = empty_game(0);
    g.plateau[1] = 1; g.plateau[8] = 3;
    jouer_coup(&g, 0, 1);
    check("4 seeds left: the game goes on", g.statut == EN_COURS);

    g = creer_partie(0, 0);
    jouer_coup(&g, 0, 2);
    g.statut = GAGNANT_0;
    a_game before = g;
    check("move after the end: 306", jouer_coup(&g, 1, 8) == ERR_PARTIE_TERMINEE);
    check("move after the end: game untouched", memcmp(&g, &before, sizeof g) == 0);
}

static void test_sens_1(void)
{
    printf("sens = 1\n");
    a_game g = empty_game(0);
    g.sens = 1;
    g.plateau[3] = 2; g.plateau[8] = 5;
    jouer_coup(&g, 0, 3);
    check("sowing goes 2, 1", g.plateau[2] == 1 && g.plateau[1] == 1 && g.plateau[3] == 0);

    g = empty_game(0);
    g.sens = 1;
    g.plateau[1] = 3; g.plateau[10] = 1; g.plateau[11] = 1; g.plateau[7] = 5;
    jouer_coup(&g, 0, 1);
    check("sows 0, 11, 10 then captures 10 and 11 (4 points), no out-of-bounds",
          g.score_joueurs[0] == 4 && g.plateau[10] == 0 && g.plateau[11] == 0 && g.plateau[0] == 1);
}

static void test_display(void)
{
    printf("affichage_map\n");
    char buffer[512];
    a_game g = creer_partie(0, 0);

    check("new game: returns 0", affichage_map(&g, buffer, sizeof buffer) == 0);
    check("new game: exact text",
          strcmp(buffer,
                 "joueur 1 : 0 points\n"
                 " 12   11   10    9    8    7\n"
                 "[ 4] [ 4] [ 4] [ 4] [ 4] [ 4]\n"
                 "[ 4] [ 4] [ 4] [ 4] [ 4] [ 4]\n"
                 "  1    2    3    4    5    6\n"
                 "joueur 0 : 0 points\n"
                 "tour : joueur 0") == 0);

    /* every pit holds a different value, so a wrong order cannot go unnoticed */
    g = empty_game(0);
    for (int k = 0; k < NOMBRE_CASE; k++) g.plateau[k] = k + 1;
    g.score_joueurs[0] = 7;
    g.score_joueurs[1] = 3;
    const char *expected =
        "joueur 1 : 3 points\n"
        " 12   11   10    9    8    7\n"
        "[12] [11] [10] [ 9] [ 8] [ 7]\n"
        "[ 1] [ 2] [ 3] [ 4] [ 5] [ 6]\n"
        "  1    2    3    4    5    6\n"
        "joueur 0 : 7 points\n"
        "tour : joueur 0";
    affichage_map(&g, buffer, sizeof buffer);
    check("distinct pits: right order (pit 12 holds 12 seeds)", strcmp(buffer, expected) == 0);

    /* every buffer size: success exactly when the text fits, never an overflow */
    size_t len = strlen(expected);
    int bad = 0;
    for (size_t size = 1; size <= len + 3; size++) {
        char *heap = malloc(size);              /* exact size: a sanitizer sees any overflow */
        int r = affichage_map(&g, heap, size);
        if ((r == 0) != (size >= len + 1)) bad++;
        if (strlen(heap) >= size) bad++;        /* always a valid string */
        free(heap);
    }
    check("every buffer size from 1 to len + 3", bad == 0);
    check("size 0 and NULL buffer are refused", affichage_map(&g, buffer, 0) != 0 && affichage_map(&g, NULL, 10) != 0);
}

/* plays `count` complete random games and checks the invariants */
static void test_random_games(int count)
{
    printf("%d random games\n", count);
    int bad = 0, stuck = 0, endless = 0;
    long moves_played = 0;

    rng_state = 2463534242u;
    for (int n = 0; n < count; n++) {
        a_game g = creer_partie(n % 2, 0);
        int moves = 0;

        while (g.statut == EN_COURS && moves < MAX_MOVES) {
            int legal[NOMBRE_CASE], count_legal = 0;

            for (int pit = 0; pit < NOMBRE_CASE; pit++) {
                if (tester_coup(&g, g.tour, pit) == COUP_OK) legal[count_legal++] = pit;
            }
            if (count_legal == 0) { stuck++; break; }       /* EN_COURS but nobody can play */

            int player = g.tour;
            int pit = legal[rng_next() % (unsigned) count_legal];
            if (jouer_coup(&g, player, pit) != COUP_OK) { bad++; break; }
            if (seeds_total(&g) != 48) { bad++; break; }
            moves++;
            moves_played++;
        }
        if (g.statut == EN_COURS && moves >= MAX_MOVES) endless++;
        if (g.statut != EN_COURS) {
            a_game before = g;
            if (tester_coup(&g, g.tour, 0) != ERR_PARTIE_TERMINEE) bad++;
            if (jouer_coup(&g, g.tour, 0) != ERR_PARTIE_TERMINEE) bad++;
            if (memcmp(&g, &before, sizeof g) != 0) bad++;
        }
    }
    printf("  (%ld moves played)\n", moves_played);
    check("every legal move accepted, 48 seeds after every move", bad == 0);
    check("no position where the game is on but nobody can play", stuck == 0);
    check("no endless game", endless == 0);
}

/* the same games with sens 0 and sens 1 (mirrored moves) must stay identical under mirror() */
static void test_mirror_games(int count)
{
    printf("%d mirrored games (sens 0 vs sens 1)\n", count);
    int differences = 0;

    rng_state = 88172645u;
    for (int n = 0; n < count && !differences; n++) {
        a_game g0 = creer_partie(n % 2, 0);
        a_game g1 = creer_partie(n % 2, 1);
        int moves = 0;

        while (g0.statut == EN_COURS && moves < MAX_MOVES && !differences) {
            int legal[NOMBRE_CASE], count_legal = 0;

            for (int pit = 0; pit < NOMBRE_CASE; pit++) {
                RESULTAT_COUP a = tester_coup(&g0, g0.tour, pit);
                RESULTAT_COUP b = tester_coup(&g1, g1.tour, mirror(pit));
                if (a != b) differences++;
                if (a == COUP_OK) legal[count_legal++] = pit;
            }
            if (count_legal == 0 || differences) break;

            int player = g0.tour;
            int pit = legal[rng_next() % (unsigned) count_legal];
            if (jouer_coup(&g0, player, pit) != jouer_coup(&g1, player, mirror(pit))) differences++;
            for (int k = 0; k < NOMBRE_CASE; k++) {
                if (g0.plateau[k] != g1.plateau[mirror(k)]) differences++;
            }
            if (g0.score_joueurs[0] != g1.score_joueurs[0] || g0.score_joueurs[1] != g1.score_joueurs[1]
                || g0.tour != g1.tour || g0.statut != g1.statut) differences++;
            moves++;
        }
    }
    check("sens 1 is exactly the mirror image of sens 0 (tester, jouer, coup_restant)", differences == 0);
}

/* opponent row empty + own row = every combination of 0..12 seeds per pit:
 * tester_coup and coup_restant must agree with a real simulation of the sowing */
static void test_exhaustive_feeding(void)
{
    printf("exhaustive feeding check\n");
    long positions = 0, wrong_restant = 0, wrong_tester = 0;

    for (int sens = 0; sens < 2; sens++) {
        for (int player = 0; player < 2; player++) {
            int own = (player == 0) ? 0 : 6;
            int c[6];

            for (c[0] = 0; c[0] <= 12; c[0]++) for (c[1] = 0; c[1] <= 12; c[1]++)
            for (c[2] = 0; c[2] <= 12; c[2]++) for (c[3] = 0; c[3] <= 12; c[3]++)
            for (c[4] = 0; c[4] <= 12; c[4]++) for (c[5] = 0; c[5] <= 12; c[5]++) {
                a_game g = empty_game(player);
                int any_seed = 0, any_feed = 0;

                g.sens = sens;
                for (int k = 0; k < 6; k++) {
                    g.plateau[own + k] = c[k];
                    if (c[k]) any_seed = 1;
                }
                for (int k = 0; k < 6; k++) {
                    if (c[k] && simulate_feeds(&g, player, own + k)) any_feed = 1;
                }
                positions++;
                if (coup_restant(&g, player) != (!any_seed || !any_feed)) wrong_restant++;
                for (int k = 0; k < 6; k++) {
                    if (!c[k]) continue;
                    RESULTAT_COUP expected = simulate_feeds(&g, player, own + k) ? COUP_OK : ERR_COUP_ILLEGAL;
                    if (tester_coup(&g, player, own + k) != expected) wrong_tester++;
                }
            }
        }
    }
    printf("  (%ld positions)\n", positions);
    check("coup_restant agrees with the simulation", wrong_restant == 0);
    check("tester_coup (305) agrees with the simulation", wrong_tester == 0);
}

int main(int argc, char **argv)
{
    int long_run = (argc > 1 && strcmp(argv[1], "--long") == 0);

    test_new_game();
    test_error_codes();
    test_feeding_rule();
    test_sowing_and_captures();
    test_end_of_game();
    test_sens_1();
    test_display();
    test_random_games(long_run ? 20000 : 1000);
    test_mirror_games(long_run ? 20000 : 1000);
    if (long_run) test_exhaustive_feeding();

    printf("\n%d checks, %d failed: %s\n", checks, failures, failures ? "SOME TESTS FAIL" : "ALL TESTS PASS");
    return failures ? 1 : 0;
}