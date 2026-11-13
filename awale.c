#include "awale.h"
#include <stdio.h>
#include <assert.h>



a_game creer_partie(int starting_player , int gameSens){

    // check the arguments

    assert(gameSens == 1 || gameSens == 0);
    assert(starting_player == 0 || starting_player == 1);
    


    a_game partie;

    // every pit starts with the same number of seeds

    for (int i = 0; i < NOMBRE_CASE; i++) partie.plateau[i] = GRAINE_DEPART;

    
    partie.score_joueurs[0] = 0;
    partie.score_joueurs[1] = 0;
    partie.tour = starting_player;
    partie.statut = EN_COURS;
    partie.sens = gameSens;


    return partie;
}




RESULTAT_COUP tester_coup(const a_game *game,int joueur, int coup){

    // game already over, nothing can be played (checked first)

    if (game->statut != EN_COURS) return ERR_PARTIE_TERMINEE;

    // wrong turn

    else if (game->tour != joueur) return ERR_PAS_TON_TOUR;

    // pit must be 0..11, check it before reading plateau[coup]

    else if (coup < 0 || coup > 11) return ERR_CASE_HORS_LIMITES;

    // pit belongs to the other player

    else if ((coup < 6 && joueur == 1) || (coup > 5 && joueur == 0) ) return ERR_CASE_PAS_A_TOI;

    // nothing to sow
    else if ( game->plateau[coup] == 0) return ERR_CASE_VIDE ; 
    
    // starvation: if the opponent has no seeds, the move must feed him
    
    int straving_1 = 1, straving_0 = 1;

    for (int i = 0; i < 6; i++) if(game->plateau[i] != 0) {straving_0 = 0; break;}
    for (int i = 6; i < 12; i++) if(game->plateau[i] != 0) {straving_1 = 0; break;}

    int feeds;
 
    if (joueur == 0){
        if (game->sens == 0) feeds = (coup + game->plateau[coup] >= 6);
        else feeds = (game->plateau[coup] > coup);
    }
    else {
        if (game->sens == 0) feeds = (coup + game->plateau[coup] >= 12);
        else feeds = (game->plateau[coup] >= coup - 5);
    }
 
    if ( ((joueur == 0 && straving_1) || (joueur == 1 && straving_0)) && !feeds ) return ERR_COUP_ILLEGAL;

    return COUP_OK;

}

RESULTAT_COUP jouer_coup(a_game *game,int joueur, int coup){
 
    RESULTAT_COUP res = tester_coup(game, joueur, coup);   /* run the checks once */
 
    if (res == COUP_OK){
 
        /* sowing */
        int numSeed = game->plateau[coup];
        int i = coup;
        game->plateau[coup] = 0;                /* the start pit is emptied first */
 
        while (numSeed > 0){
 
            if (game->sens == 0){               /* indices go up */
                i++;
                if (i > 11) i = 0;
            }
            else {                              /* indices go down */
                i--;
                if (i < 0) i = 11;
            }
 
            if (i == coup) continue;            /* skip the start pit (12 seeds or more) */
 
            game->plateau[i]++;
            numSeed--;
        }
        /* i is now the pit of the last seed */
 
        if (joueur == 0) game->tour = 1;
        else game->tour = 0;
 
        /* capture */
        a_game before = *game;                  /* copy, to undo a grand slam */
 
        int capture = 1;
        while (capture){
 
            /* check both ends, going back can leave the board */
            int opponent_side = (joueur == 0 && i >= 6 && i <= 11)
                             || (joueur == 1 && i >= 0 && i <= 5);
 
            if (opponent_side && (game->plateau[i] == 2 || game->plateau[i] == 3)){
 
                game->score_joueurs[joueur] += game->plateau[i];
                game->plateau[i] = 0;
 
                if (game->sens == 0) i--;       /* go back against the sowing direction */
                else i++;
            }
            else capture = 0;                   /* not 2 or 3, stop */
        }
 
        /* grand slam: taking the whole row is allowed but captures nothing */
        if (game->score_joueurs[joueur] > before.score_joueurs[joueur]){
 
            int row_empty = 1;
            int start = (joueur == 0) ? 6 : 0;
 
            for (int k = start; k < start + 6; k++){
                if (game->plateau[k] != 0) row_empty = 0;
            }
            if (row_empty) *game = before;
        }
 
        /* end of game */
        int nbrSeed0 = 0, nbrSeed1 = 0;         /* seeds left on each side */
 
        for (int k = 0; k < 6; k++) nbrSeed0 += game->plateau[k];
        for (int k = 6; k < 12; k++) nbrSeed1 += game->plateau[k];
 
        if (game->score_joueurs[joueur] >= POINT_GAGNER){
 
            if (joueur == 0) game->statut = GAGNANT_0;
            else game->statut = GAGNANT_1;
        }
        else if (coup_restant(game, game->tour) == 1 || nbrSeed0 + nbrSeed1 <= 3){
 
            /* the game also ends if the player to move is stuck or if 3 seeds or fewer are left
             * (this stops some endless cycles). Each side keeps its own seeds. */
 
            for (int k = 0; k < 6; k++){
                game->score_joueurs[0] += game->plateau[k];
                game->plateau[k] = 0;
            }
            for (int k = 6; k < 12; k++){
                game->score_joueurs[1] += game->plateau[k];
                game->plateau[k] = 0;
            }
 
            if (game->score_joueurs[0] > game->score_joueurs[1]) game->statut = GAGNANT_0;
            else if (game->score_joueurs[0] < game->score_joueurs[1]) game->statut = GAGNANT_1;
            else game->statut = EGALITE;
        }
 
        return COUP_OK;
    }
 
    else return res;
 
}


int coup_restant(const a_game *game, int joueur){
 
    // a player with an empty side is stuck
 
    if (joueur == 0 ){
        int empty_0 = 0;
 
        for ( int i =0; i < 6; i++){
 
            if (game->plateau[i] != 0) empty_0 = 1;
 
        }
 
        if (empty_0 == 0) return 1;
    }
 
    if (joueur == 1 ){
        int empty_1 = 0;
        for ( int i =6; i < 12; i++){
 
            if (game->plateau[i] != 0) empty_1 = 1;
 
        }
 
        if (empty_1 == 0) return 1;
    }
 
    // opponent side empty: stuck unless a pit can reach it
    // reaching it depends on the sowing direction
 
    if (joueur == 0 ){
 
        int empty_1 = 0;
        for ( int i =6; i < 12; i++){
 
            if (game->plateau[i] != 0) empty_1 = 1;
 
        }
 
        if (empty_1 == 0) { // the opponent has no seeds, we must feed him or the game ends
 
            int feed = 0;   
 
            for (int i = 0; i < 6; i++){
 
                if (game->sens == 0){
                    // going up: n seeds from pit i reach pit i + n, his row starts at 6
                    if (game->plateau[i] + i >= 6) feed = 1;
                }
                else {
                    // going down: pit i, i-1, ... 0 then 11, so i + 1 seeds are needed
                    if (game->plateau[i] > i) feed = 1;
                }
 
            }
 
            if (feed == 0) return 1;
 
        }
 
    }
 
    if (joueur == 1 ){
 
        int empty_0 = 0;
        for ( int i =0; i < 6; i++){
 
            if (game->plateau[i] != 0) empty_0 = 1;
 
        }
 
        if (empty_0 == 0) { // the opponent has no seeds, we must feed him or the game ends
 
            int feed = 0;   
 
            for (int i = 6; i < 12; i++){
 
                if (game->sens == 0){
                    // going up: pit 12 wraps to 0, so i + n >= 12
                    if (game->plateau[i] + i >= 12) feed = 1;
                }
                else {
                    // going down: i - 5 seeds are needed to reach pit 5
                    if (game->plateau[i] >= i - 5) feed = 1;
                }
 
            }
 
            if (feed == 0) return 1;
 
        }
 
    }
 
    return 0;
 
}
 




int affichage_map(const a_game *game, char* buffer, size_t taille){

    size_t pos = 0; 
    int n; 

    if (buffer == NULL || taille == 0) return 1;
    buffer[0] = '\0';

    n = snprintf(buffer + pos, taille - pos, "joueur 1 : %d points\n", game->score_joueurs[1]);
    if (n < 0 || (size_t) n >= taille - pos) return 1;
    pos += n;

    n = snprintf(buffer + pos, taille - pos, " 12   11   10    9    8    7\n");
    if (n < 0 || (size_t) n >= taille - pos) return 1;
    pos += n;

    for (int i = 11; i > 6 ; i--){

        n = snprintf(buffer + pos, taille - pos, "[%2d] ", game->plateau[i]);
        if (n < 0 || (size_t) n >= taille - pos) return 1;
        pos += n; 

    }
    n = snprintf(buffer + pos, taille - pos, "[%2d]\n", game->plateau[6]);
    if (n < 0 || (size_t) n >= taille - pos) return 1;
    pos += n;

    for (int i = 0; i < 5 ; i++){

        n = snprintf(buffer + pos, taille - pos, "[%2d] ", game->plateau[i]);
        if (n < 0 || (size_t) n >= taille - pos) return 1;
        pos += n; 

    }
    n = snprintf(buffer + pos, taille - pos, "[%2d]\n", game->plateau[5]);
    if (n < 0 || (size_t) n >= taille - pos) return 1;
    pos += n;

    n = snprintf(buffer + pos, taille - pos, "  1    2    3    4    5    6\n");
    if (n < 0 || (size_t) n >= taille - pos) return 1;
    pos += n;

    n = snprintf(buffer + pos, taille - pos, "joueur 0 : %d points\n", game->score_joueurs[0]);
    if (n < 0 || (size_t) n >= taille - pos) return 1;
    pos += n;

    n = snprintf(buffer + pos, taille - pos, "tour : joueur %d", game->tour);
    if (n < 0 || (size_t) n >= taille - pos) return 1;

    return 0; 

}

