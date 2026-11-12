#ifndef ELO_H
#define ELO_H

#include <stddef.h>
#include "protocol.h"

/* Elo ranking: pure computation + a table of the rated players + a text file to keep it.
 * Knows nothing about sockets or about the game rules. */

#define ELO_START   1000        /* rating of a player who has never played */
#define ELO_K       32          /* how much one game can move a rating */
#define MAX_RATED   100         /* size of the table: a game between two new players is not rated if it is full */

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
 * Zero-sum: A gains exactly what B loses (the total of the two ratings never changes). */
void elo_new_ratings(int rating_a, int rating_b, double score_a, int *new_a, int *new_b);

void ratings_init(rating_table_t *t);

/* The entry of `name`, or NULL if he has never played a rated game. */
const rating_t *ratings_find(const rating_table_t *t, const char *name);

/* Records a finished game: result 1 = A won, 0 = draw, -1 = B won. Creates the missing players at
 * ELO_START. Returns 0 (and the old/new rating of each player), or -1 if the table has no room for
 * a new player (nothing is changed then). */
int ratings_record(rating_table_t *t, const char *name_a, const char *name_b, int result,
                   int *old_a, int *new_a, int *old_b, int *new_b);

/* Copies in `out` (room for `max` pointers) the best players, best first (ties: more wins, then
 * name). Returns how many. */
int ratings_top(const rating_table_t *t, int max, const rating_t **out);

/* File "AWALE-RATINGS 1", then one line per player: "<name> <rating> <wins> <losses> <draws>".
 * ratings_save writes a temporary file then renames it (an interrupted write never corrupts the
 * old file). Returns 0, or -1 (perror already called). */
int ratings_save(const rating_table_t *t, const char *path);

/* Returns 0 (loaded), 1 (the file does not exist: empty table) or -1 (the file is invalid: message
 * on stderr, table empty). Strict: header, valid usernames, no duplicate, numbers only. */
int ratings_load(rating_table_t *t, const char *path);

#endif
