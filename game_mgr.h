#ifndef GAME_MGR_H
#define GAME_MGR_H


#define MAX_GAME 10
#include "awale.h"
#include "client_mgr.h"
#include "save.h"          /* for MAX_MOVES */


typedef struct{

    
    a_game game;
    client_t *joueur1;
    client_t *joueur2;
    int game_id; /* starts at 1, never reused */
    int in_use; /* 0 if the slot is free, 1 if a game is running */
    int starting_player;        /* 0: joueur1 started, 1: joueur2 (needed for the save file) */
    int moves[MAX_MOVES];       /* pits played so far, 1 to 12 (protocol numbers) */
    int nb_moves;               /* how many are stored (max MAX_MOVES) */
    int moves_overflow;         /* 1 if the game went over MAX_MOVES, it won't be saved */

} game_t;

typedef struct {
    game_t slots[MAX_GAME];    /* the games */
    int    next_id;             /* id of the next game */
} game_table_t;


/* Empties the table. Call it once at server start. */
void games_init(game_table_t *t);

/* Fills a free slot with a new game between p1 and p2. Returns NULL if the table is full. */
game_t * games_create(game_table_t *t, client_t *p1, client_t *p2, int starting_player);


/* Finds a game by id, NULL if there is none. */
game_t * game_find_by_id(game_table_t *t, int gameID);

/* Remembers a valid move (pit 1 to 12) for the save file. Sets moves_overflow past MAX_MOVES. */
void game_record_move(game_t *g, int pit);

/* Frees a slot so it can be reused. */
void game_release(game_t * g);


#endif