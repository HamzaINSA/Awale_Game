#include <string.h>
#include "game_mgr.h"


void games_init(game_table_t *t){

    memset(t, 0, sizeof * t);
    t->next_id = 1;
    for (int i = 0; i < MAX_GAME; i++){

        t->slots[i].in_use = 0;

    }

}

game_t * games_create( game_table_t *t, client_t *p1, client_t *p2, int starting_player){

    for (int i =0; i < MAX_GAME; i++){
        game_t *gameR = &t->slots[i];
        if (gameR->in_use == 0){
            gameR->game = creer_partie(starting_player, 0);
            gameR->joueur1 = p1;
            gameR->joueur2 = p2;
            gameR->game_id = t->next_id++;
            gameR->in_use = 1;
            return gameR;
        }
    }
    return NULL;
}


game_t * game_find_by_id(game_table_t *t, int gameID){

    for (int i = 0; i < MAX_GAME; i ++){
        if (t->slots[i].game_id == gameID && t->slots[i].in_use) return &t->slots[i];
    }
    return NULL;
}


void game_release(game_t * g){

    if ( g->in_use == 1){

        g->in_use = 0;
        g->joueur1 = NULL;
        g->joueur2 = NULL;
        g->game_id = 0;
    }
}