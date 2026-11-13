#ifndef SAVE_H
#define SAVE_H

#include <stdio.h>
#include <stddef.h>
#include "protocol.h"

/* Finished games are saved as text and can be replayed offline.
 *
 * Who played, who started and the pits played are enough: awale.c rebuilds the rest.
 * One game per file:
 *
 *     AWALE-SAVE 1
 *     game 3
 *     player1 alice            (accepted the challenge, pits 1-6)
 *     player2 bob              (the challenger, pits 7-12)
 *     first 0                  (0: player1 started, 1: player2)
 *     moves 3 8 1 12 ...       (pits 1-12, numbered like in the protocol)
 *     score 26 5
 *     result WIN alice         (WIN <name> or DRAW, aborted games are not saved) */

#define MAX_MOVES 1000          /* longer games are not saved */
#define SAVE_TEXT_SIZE 8192     /* room for the biggest save file */

typedef struct {
    int  game_id;
    char player1[MAX_USERNAME + 1];
    char player2[MAX_USERNAME + 1];
    int  first;                 /* 0 or 1 */
    int  nb_moves;
    int  moves[MAX_MOVES];      /* pits 1 to 12 */
    int  score1;
    int  score2;
    char result[MAX_USERNAME + 8];
} saved_game_t;

/* Text of the save file into `out`. Returns 0, or -1 if it does not fit or is invalid. */
int save_format(const saved_game_t *sg, char *out, size_t size);

/* Reads the text of a save file. Strict: all lines in order, valid values (names, pits 1-12,
 * first 0/1, at most MAX_MOVES moves). Returns 0, or -1. */
int save_parse(const char *text, saved_game_t *sg);

/* Creates `dir` if needed and writes "<dir>/game_<date>-<time>_<id>.txt" (never overwrites).
 * The path is copied into `path`. Returns 0, or -1 (perror called). */
int save_write(const char *dir, const saved_game_t *sg, char *path, size_t path_size);

/* Reads and parses a save file. Returns 0, or -1 (message on stderr). */
int save_read(const char *path, saved_game_t *sg);

/* Replays the game on `out`, one board after each move, and waits for Enter on `in` after each
 * (unless `in` is NULL or at end of file). The moves are played again with the rules of awale.c,
 * so a bad file is caught: returns 0 if every move is legal and the final scores match the file,
 * else -1 (message on `out`). */
int save_replay(const saved_game_t *sg, FILE *out, FILE *in);

#endif
