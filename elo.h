#ifndef ELO_H
#define ELO_H

#include <stddef.h>
#include "protocol.h"

/* Elo ranking: the computation, a table of rated players and a text file to keep it.
 * No sockets and no game rules here. */

#define ELO_START   1000        /* rating of a player who never played */
#define ELO_K       32          /* how much one game can move a rating */
#define MAX_RATED   100         /* table size (a game is not rated if a new player does not fit) */

typedef struct {
    char name[MAX_USERNAME + 1];
    int  rating;
    int  wins;
    int  losses;
    int  draws;
} rating_t;

typedef struct {
    rating_t players[MAX_RATED];
    int      count;
} rating_table_t;

/* New ratings after a game between A and B. `score_a` is 1.0 (A won), 0.5 (draw) or 0.0 (A lost).
 * Zero-sum: A gains exactly what B loses. */
void elo_new_ratings(int rating_a, int rating_b, double score_a, int *new_a, int *new_b);

void ratings_init(rating_table_t *t);

/* The entry for `name`, or NULL if he never played a rated game. */
const rating_t *ratings_find(const rating_table_t *t, const char *name);

/* Records a finished game: result 1 = A won, 0 = draw, -1 = B won. Missing players start at ELO_START.
 * Returns 0 (with the old and new rating of each), or -1 if a new player does not fit (nothing changes). */
int ratings_record(rating_table_t *t, const char *name_a, const char *name_b, int result,
                   int *old_a, int *new_a, int *old_b, int *new_b);

/* Fills `out` (room for `max` pointers) with the best players, best first (ties: more wins, then name).
 * Returns how many. */
int ratings_top(const rating_table_t *t, int max, const rating_t **out);

/* File format: "AWALE-RATINGS 1", then one line per player: "<name> <rating> <wins> <losses> <draws>".
 * ratings_save writes a temporary file then renames it, so an interrupted write cannot damage the old
 * file. Returns 0, or -1 (perror called). */
int ratings_save(const rating_table_t *t, const char *path);

/* Returns 0 (loaded), 1 (no such file: empty table) or -1 (invalid file: message on stderr, empty table).
 * Strict: header, valid names, no duplicates, numbers only. */
int ratings_load(rating_table_t *t, const char *path);

#endif
