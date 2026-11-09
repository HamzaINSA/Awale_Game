#ifndef GAME_MGR_H
#define GAME_MGR_H


#define MAX_GAME 10
#include "awale.h"
#include "client_mgr.h"


typedef struct{

    
    a_game game;
    client_t *joueur1;
    client_t *joueur2;
    int game_id; /* compteur qui commence a 1 */
    int in_use; /* 0 if the case is free, 1 if it s a game in progress*/

} game_t;

typedef struct {
    game_t slots[MAX_GAME];    /* le tableau de parties */
    int    next_id;             /* le numéro que recevra la PROCHAINE partie */
} game_table_t;


/*  Prépare la table vide, une seule fois, au démarrage du serveur*/
void games_init(game_table_t *t);

/*remplit un slot du tableau avec un nouvel element*/
game_t * games_create(game_table_t *t, client_t *p1, client_t *p2, int starting_player);


/* find a game from an game_id*/
game_t * game_find_by_id(game_table_t *t, int gameID);

/* free a game_t struct to be able to remplace it by a new one in the future*/
void game_release(game_t * g);


#endif