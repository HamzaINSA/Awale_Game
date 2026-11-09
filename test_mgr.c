/* test_mgr.c - tests of game_mgr.c (no network: clients are dummy structs). */

#include <stdio.h>
#include "game_mgr.h"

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

static void test_init(void)
{
    printf("games_init\n");
    game_table_t t;
    games_init(&t);

    check("next_id starts at 1", t.next_id == 1);
    int all_free = 1;
    for (int i = 0; i < MAX_GAME; i++) {
        if (t.slots[i].in_use) all_free = 0;
    }
    check("every slot is free", all_free);
    check("find_by_id(1) on empty table: NULL", game_find_by_id(&t, 1) == NULL);
    check("find_by_id(0) on empty table: NULL (free slots have id 0)", game_find_by_id(&t, 0) == NULL);
}

static void test_create_and_find(void)
{
    printf("games_create / game_find_by_id\n");
    game_table_t t;
    client_t a, b, c, d;
    games_init(&t);

    game_t *g1 = games_create(&t, &a, &b, 0);
    check("1st creation: not NULL", g1 != NULL);
    check("1st game_id == 1", g1 && g1->game_id == 1);
    check("in_use set", g1 && g1->in_use == 1);
    check("players stored", g1 && g1->joueur1 == &a && g1->joueur2 == &b);
    check("fresh board: 4 seeds in pit 0 and pit 11",
          g1 && g1->game.plateau[0] == 4 && g1->game.plateau[11] == 4);
    check("fresh board: scores 0-0", g1 && g1->game.score_joueurs[0] == 0 && g1->game.score_joueurs[1] == 0);
    check("starting player 0 stored as turn", g1 && g1->game.tour == 0);
    check("find_by_id(1) returns the same game", game_find_by_id(&t, 1) == g1);

    game_t *g2 = games_create(&t, &c, &d, 1);
    check("2nd creation: not NULL and different slot", g2 != NULL && g2 != g1);
    check("2nd game_id == 2", g2 && g2->game_id == 2);
    check("starting player 1 stored as turn", g2 && g2->game.tour == 1);
    check("find_by_id(2) returns the 2nd game", game_find_by_id(&t, 2) == g2);
    check("find_by_id(1) still the 1st game", game_find_by_id(&t, 1) == g1);
    check("find_by_id(99): NULL", game_find_by_id(&t, 99) == NULL);
}

static void test_full_table(void)
{
    printf("full table\n");
    game_table_t t;
    client_t a, b;
    games_init(&t);

    int created = 0;
    for (int i = 0; i < MAX_GAME; i++) {
        if (games_create(&t, &a, &b, 0) != NULL) created++;
    }
    check("MAX_GAME creations succeed", created == MAX_GAME);
    check("one more: NULL", games_create(&t, &a, &b, 0) == NULL);
    check("ids are 1..MAX_GAME", game_find_by_id(&t, 1) != NULL && game_find_by_id(&t, MAX_GAME) != NULL);
}

static void test_release(void)
{
    printf("game_release\n");
    game_table_t t;
    client_t a, b, c, d;
    games_init(&t);

    game_t *g1 = games_create(&t, &a, &b, 0);
    game_t *g2 = games_create(&t, &c, &d, 0);
    game_release(g1);

    check("released game: not found any more", game_find_by_id(&t, 1) == NULL);
    check("released game: in_use 0", g1->in_use == 0);
    check("released game: players cleared", g1->joueur1 == NULL && g1->joueur2 == NULL);
    check("other game untouched", game_find_by_id(&t, 2) == g2 && g2->joueur1 == &c);

    game_release(g1);   /* releasing twice must be harmless */
    check("double release: harmless", game_find_by_id(&t, 2) == g2);

    game_t *g3 = games_create(&t, &a, &b, 0);
    check("slot reused after release", g3 == g1);
    check("... with a NEW id (3, never reused)", g3 && g3->game_id == 3);
    check("old id 1 still not found", game_find_by_id(&t, 1) == NULL);

    /* full table, free one slot in the middle, create again */
    game_table_t f;
    games_init(&f);
    for (int i = 0; i < MAX_GAME; i++) games_create(&f, &a, &b, 0);
    game_release(game_find_by_id(&f, 5));
    game_t *g = games_create(&f, &c, &d, 0);
    check("full table + 1 release: creation succeeds again", g != NULL);
    check("... and takes the freed slot", g == &f.slots[4]);
}

int main(void)
{
    test_init();
    test_create_and_find();
    test_full_table();
    test_release();
    printf("\n%d checks, %d failed: %s\n", checks, failures, failures ? "SOME TESTS FAIL" : "ALL TESTS PASS");
    return failures ? 1 : 0;
}
