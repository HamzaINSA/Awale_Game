#ifndef SAVE_H
#define SAVE_H

#include <stdio.h>
#include <stddef.h>
#include "protocol.h"

/* Finished games saved to a text file, and offline replay.
 *
 * A game is fully described by who played, who started and the list of pits played: the rules
 * in awale.c give the rest back. Format of a save file (one game per file):
 *
 *     AWALE-SAVE 1
 *     game 3
 *     player1 alice            <- the one who ACCEPTED (pits 1-6)
 *     player2 bob              <- the challenger (pits 7-12)
 *     first 0                  <- 0: player1 started, 1: player2 started
 *     moves 3 8 1 12 ...       <- pits, numbered 1-12 as in the protocol
 *     score 26 5
 *     result WIN alice         <- WIN <name> | DRAW   (aborted games are NOT saved)
 */

#define MAX_MOVES 1000          /* a game with more moves is not saved */
#define SAVE_TEXT_SIZE 8192     /* room for the biggest save file */

typedef struct {
    int  game_id;
    char player1[MAX_USERNAME + 1];
    char player2[MAX_USERNAME + 1];
    int  first;                 /* 0 or 1 */
    int  nb_moves;
    int  moves[MAX_MOVES];      /* pits 1..12 */
    int  score1;
    int  score2;
    char result[MAX_USERNAME + 8];
} saved_game_t;

/* Writes the text of the save file into `out`. Returns 0, or -1 if it does not fit / is invalid. */
int save_format(const saved_game_t *sg, char *out, size_t size);

/* Reads the text of a save file. Strict: every line must be present, in order, with valid
 * values (usernames, pits 1-12, first 0/1, at most MAX_MOVES moves). Returns 0, or -1. */
int save_parse(const char *text, saved_game_t *sg);

/* Creates `dir` if needed and writes the game in "<dir>/game_<date>-<time>_<id>.txt" (never
 * overwrites a file). The path is copied into `path`. Returns 0, or -1 (perror already called). */
int save_write(const char *dir, const saved_game_t *sg, char *path, size_t path_size);

/* Reads and parses a save file. Returns 0, or -1 (an error message is printed to stderr). */
int save_read(const char *path, saved_game_t *sg);

/* Replays the game on `out`, one board after each move. After each board, waits for a line on `in`
 * (Enter) unless `in` is NULL or at end of file. The moves are played again by the rules of
 * awale.c, so a corrupted file is detected: returns 0 if everything is consistent (every move
 * legal, final scores equal to the saved ones), else -1 (message on `out`). */
int save_replay(const saved_game_t *sg, FILE *out, FILE *in);

#endif
