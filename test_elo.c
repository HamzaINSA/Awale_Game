/* test_elo.c - tests of elo.c (no network). */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "elo.h"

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

static void test_formula(void)
{
    printf("elo_new_ratings\n");
    int a, b;

    elo_new_ratings(1000, 1000, 1.0, &a, &b);
    check("equal players, A wins: 1016 / 984", a == 1016 && b == 984);
    elo_new_ratings(1000, 1000, 0.0, &a, &b);
    check("equal players, A loses: 984 / 1016", a == 984 && b == 1016);
    elo_new_ratings(1000, 1000, 0.5, &a, &b);
    check("equal players, draw: nothing moves", a == 1000 && b == 1000);
    elo_new_ratings(1200, 1000, 1.0, &a, &b);
    check("the favourite (1200) wins: +8 only", a == 1208 && b == 992);
    elo_new_ratings(1000, 1200, 1.0, &a, &b);
    check("the underdog (1000) wins: +24", a == 1024 && b == 1176);
    elo_new_ratings(1200, 1000, 0.5, &a, &b);
    check("draw, favourite 1200: he loses 8", a == 1192 && b == 1008);

    int zero_sum = 1;
    for (int ra = 0; ra <= 2400; ra += 150) {
        for (int rb = 0; rb <= 2400; rb += 170) {
            for (int k = 0; k < 3; k++) {
                elo_new_ratings(ra, rb, k * 0.5, &a, &b);
                if (a + b != ra + rb) zero_sum = 0;
            }
        }
    }
    check("the total of the two ratings never changes", zero_sum);
}

static void test_table(void)
{
    printf("rating table\n");
    rating_table_t t;
    int oa, na, ob, nb;
    ratings_init(&t);

    check("empty table: nobody found", ratings_find(&t, "alice") == NULL);
    check("record alice beats bob", ratings_record(&t, "alice", "bob", 1, &oa, &na, &ob, &nb) == 0);
    check("... new players start at 1000", oa == 1000 && ob == 1000);
    check("... new ratings 1016 / 984", na == 1016 && nb == 984);
    const rating_t *a = ratings_find(&t, "alice"), *b = ratings_find(&t, "bob");
    check("... stored with the counters", a && b && a->rating == 1016 && a->wins == 1 && a->losses == 0
          && b->rating == 984 && b->losses == 1 && b->wins == 0);

    ratings_record(&t, "bob", "alice", 0, &oa, &na, &ob, &nb);
    check("a draw: one draw each, bob (984) gains a little", ratings_find(&t, "alice")->draws == 1
          && ratings_find(&t, "bob")->draws == 1 && na > oa);
    ratings_record(&t, "bob", "alice", -1, &oa, &na, &ob, &nb);
    check("result -1: the second one (alice) wins", ratings_find(&t, "alice")->wins == 2 && ratings_find(&t, "bob")->losses == 2);
    check("a table of 2 players", t.count == 2);

    ratings_record(&t, "carol", "dave", 1, &oa, &na, &ob, &nb);
    ratings_record(&t, "carol", "dave", 1, &oa, &na, &ob, &nb);
    const rating_t *top[3];
    int n = ratings_top(&t, 3, top);
    check("top 3 of 4 players: 3 results", n == 3);
    check("... sorted by rating, best first", top[0]->rating >= top[1]->rating && top[1]->rating >= top[2]->rating);
    check("... carol first (2 wins in a row)", strcmp(top[0]->name, "carol") == 0);
    const rating_t *top10[10];
    n = ratings_top(&t, 10, top10);
    check("top 10 of 4 players: 4 results", n == 4);

    /* the table is full */
    rating_table_t f;
    ratings_init(&f);
    for (int i = 0; i < MAX_RATED - 1; i += 2) {
        char x[MAX_USERNAME + 1], y[MAX_USERNAME + 1];
        snprintf(x, sizeof x, "p%03d", i);
        snprintf(y, sizeof y, "p%03d", i + 1);
        ratings_record(&f, x, y, 1, &oa, &na, &ob, &nb);
    }
    check("table full: MAX_RATED players", f.count == MAX_RATED);
    check("full: a new player cannot be added (-1), nothing changes",
          ratings_record(&f, "p000", "newbie", 1, &oa, &na, &ob, &nb) == -1 && f.count == MAX_RATED
          && ratings_find(&f, "p000")->wins == 1);
    check("full: two known players can still play", ratings_record(&f, "p000", "p002", 1, &oa, &na, &ob, &nb) == 0);
}

static void test_ties(void)
{
    printf("ratings_top: ties\n");
    rating_table_t t;
    int oa, na, ob, nb;
    ratings_init(&t);
    ratings_record(&t, "zed", "amy", 0, &oa, &na, &ob, &nb);      /* draw: both stay at 1000, same wins */
    const rating_t *top[2];
    check("same rating, same wins: alphabetical", ratings_top(&t, 2, top) == 2 && strcmp(top[0]->name, "amy") == 0);
}

static void test_files(void)
{
    printf("ratings_save / ratings_load\n");
    char dir[] = "/tmp/awale_elo_XXXXXX";
    char path[300];
    rating_table_t t, back;
    int oa, na, ob, nb;

    if (mkdtemp(dir) == NULL) { check("temporary directory", 0); return; }
    snprintf(path, sizeof path, "%s/ratings.txt", dir);

    ratings_init(&t);
    check("load a missing file: 1 and an empty table", ratings_load(&back, path) == 1 && back.count == 0);

    ratings_record(&t, "alice", "bob", 1, &oa, &na, &ob, &nb);
    ratings_record(&t, "carol", "alice", 0, &oa, &na, &ob, &nb);
    check("save", ratings_save(&t, path) == 0);
    char tmp[320];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    check("no temporary file left", access(tmp, F_OK) != 0);
    check("load it back", ratings_load(&back, path) == 0 && back.count == 3);
    int same = 1;
    for (int i = 0; i < t.count; i++) {
        const rating_t *x = &t.players[i], *y = ratings_find(&back, x->name);
        if (!y || x->rating != y->rating || x->wins != y->wins || x->losses != y->losses || x->draws != y->draws) same = 0;
    }
    check("... every player identical", same);

    const char *bad[] = {
        "",
        "AWALE-RATINGS 2\nalice 1000 0 0 0\n",
        "AWALE-RATINGS 1\nalice 1000 0 0\n",
        "AWALE-RATINGS 1\nalice abc 0 0 0\n",
        "AWALE-RATINGS 1\nal ice 1000 0 0 0\n",
        "AWALE-RATINGS 1\nalice 1000 0 0 0\nalice 900 1 1 1\n",
        "AWALE-RATINGS 1\nalice 1000 -1 0 0\n",
        "AWALE-RATINGS 1\nalice 1000 0 0 0 extra\n",
        "AWALE-RATINGS 1\nalice 1000 0 0 0",                       /* last line cut: no newline */
    };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        FILE *f = fopen(path, "w");
        fputs(bad[i], f);
        fclose(f);
        char name[64];
        snprintf(name, sizeof name, "invalid file #%zu is refused (-1, empty table)", i);
        check(name, ratings_load(&back, path) == -1 && back.count == 0);
    }

    remove(path);
    rmdir(dir);
}

int main(void)
{
    test_formula();
    test_table();
    test_ties();
    test_files();
    printf("\n%d checks, %d failed: %s\n", checks, failures, failures ? "SOME TESTS FAIL" : "ALL TESTS PASS");
    return failures ? 1 : 0;
}
