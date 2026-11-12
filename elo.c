#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "elo.h"

void elo_new_ratings(int rating_a, int rating_b, double score_a, int *new_a, int *new_b)
{
    double expected_a = 1.0 / (1.0 + pow(10.0, (rating_b - rating_a) / 400.0));
    int    delta      = (int) floor(ELO_K * (score_a - expected_a) + 0.5);

    *new_a = rating_a + delta;
    *new_b = rating_b - delta;
}

void ratings_init(rating_table_t *t)
{
    memset(t, 0, sizeof *t);
}

static rating_t *find(rating_table_t *t, const char *name)
{
    for (int i = 0; i < t->count; i++) {
        if (strcmp(t->players[i].name, name) == 0) return &t->players[i];
    }
    return NULL;
}

const rating_t *ratings_find(const rating_table_t *t, const char *name)
{
    return find((rating_table_t *) t, name);
}

static rating_t *add(rating_table_t *t, const char *name)
{
    if (t->count >= MAX_RATED) return NULL;
    rating_t *p = &t->players[t->count++];
    memset(p, 0, sizeof *p);
    snprintf(p->name, sizeof p->name, "%s", name);
    p->rating = ELO_START;
    return p;
}

int ratings_record(rating_table_t *t, const char *name_a, const char *name_b, int result,
                   int *old_a, int *new_a, int *old_b, int *new_b)
{
    int missing = (find(t, name_a) == NULL) + (find(t, name_b) == NULL);
    if (t->count + missing > MAX_RATED) return -1;

    rating_t *a = find(t, name_a);
    if (a == NULL) a = add(t, name_a);
    rating_t *b = find(t, name_b);
    if (b == NULL) b = add(t, name_b);

    *old_a = a->rating;
    *old_b = b->rating;
    elo_new_ratings(a->rating, b->rating, result > 0 ? 1.0 : result == 0 ? 0.5 : 0.0, new_a, new_b);
    a->rating = *new_a;
    b->rating = *new_b;

    if (result > 0)       { a->wins++;   b->losses++; }
    else if (result < 0)  { b->wins++;   a->losses++; }
    else                  { a->draws++;  b->draws++;  }
    return 0;
}

static int better(const rating_t *x, const rating_t *y)       /* 1 if x ranks before y */
{
    if (x->rating != y->rating) return x->rating > y->rating;
    if (x->wins != y->wins)     return x->wins > y->wins;
    return strcmp(x->name, y->name) < 0;
}

int ratings_top(const rating_table_t *t, int max, const rating_t **out)
{
    int n = 0;

    for (int i = 0; i < t->count; i++) {                      /* insertion into a sorted array of `max` */
        const rating_t *p = &t->players[i];
        int pos = n;
        while (pos > 0 && better(p, out[pos - 1])) pos--;
        if (pos >= max) continue;
        if (n < max) n++;
        for (int j = n - 1; j > pos; j--) out[j] = out[j - 1];
        out[pos] = p;
    }
    return n;
}

int ratings_save(const rating_table_t *t, const char *path)
{
    char tmp[300];
    int  n = snprintf(tmp, sizeof tmp, "%s.tmp", path);
    if (n < 0 || (size_t) n >= sizeof tmp) return -1;

    FILE *f = fopen(tmp, "w");
    if (f == NULL) { perror(tmp); return -1; }

    int ok = fprintf(f, "AWALE-RATINGS 1\n") > 0;
    for (int i = 0; i < t->count && ok; i++) {
        const rating_t *p = &t->players[i];
        ok = fprintf(f, "%s %d %d %d %d\n", p->name, p->rating, p->wins, p->losses, p->draws) > 0;
    }
    if (fclose(f) != 0) ok = 0;
    if (!ok || rename(tmp, path) != 0) { perror(path); remove(tmp); return -1; }
    return 0;
}

int ratings_load(rating_table_t *t, const char *path)
{
    ratings_init(t);

    FILE *f = fopen(path, "r");
    if (f == NULL) {
        if (errno == ENOENT) return 1;
        perror(path);
        return -1;
    }

    char line[256];
    int  ok = fgets(line, sizeof line, f) != NULL && strcmp(line, "AWALE-RATINGS 1\n") == 0;

    while (ok && fgets(line, sizeof line, f) != NULL) {
        char name[256], extra;
        int  rating, wins, losses, draws;

        if (sscanf(line, "%255s %d %d %d %d %c", name, &rating, &wins, &losses, &draws, &extra) != 5
            || !is_valid_username(name) || wins < 0 || losses < 0 || draws < 0
            || find(t, name) != NULL || t->count >= MAX_RATED
            || line[strlen(line) - 1] != '\n') {
            ok = 0;
            break;
        }
        rating_t *p = add(t, name);
        p->rating = rating; p->wins = wins; p->losses = losses; p->draws = draws;
    }
    fclose(f);

    if (!ok) {
        fprintf(stderr, "%s: not a valid ratings file\n", path);
        ratings_init(t);
        return -1;
    }
    return 0;
}
