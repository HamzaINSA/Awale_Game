#include "awale.h"
#include <stdio.h>
#include <assert.h>



a_game creer_partie(int starting_player , int gameSens){

    // assert verification

    assert(gameSens == 1 || gameSens == 0);
    assert(starting_player == 0 || starting_player == 1);
    

    // create the struct 

    a_game partie;

    // fill the stage, map with 4 seeds for each case

    for (int i = 0; i < NOMBRE_CASE; i++) partie.plateau[i] = GRAINE_DEPART;

    
    partie.score_joueurs[0] = 0;
    partie.score_joueurs[1] = 0;
    partie.tour = starting_player;
    partie.statut = EN_COURS;
    partie.sens = gameSens;


    return partie;
}




RESULTAT_COUP tester_coup(const a_game *game,int joueur, int coup){

    // the game is over so cannot play anymore (checked FIRST, before anything else)

    if (game->statut != EN_COURS) return ERR_PARTIE_TERMINEE;

    // verifier si c est bien a ce joueur de jouer le coup

    else if (game->tour != joueur) return ERR_PAS_TON_TOUR;

    // verifier si le coup est bien dans le bon range
    // (|| and not && : a pit cannot be both < 0 and > 11)
    // must stay BEFORE any access to game->plateau[coup]

    else if (coup < 0 || coup > 11) return ERR_CASE_HORS_LIMITES;

    // le pit n est pas a moi

    else if ((coup < 6 && joueur == 1) || (coup > 5 && joueur == 0) ) return ERR_CASE_PAS_A_TOI;

    // the pit is empty
    else if ( game->plateau[coup] == 0) return ERR_CASE_VIDE ; 
    
    // illegale moove (starve the oppenent)
    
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
 
    RESULTAT_COUP res = tester_coup(game, joueur, coup);   /* called once, result kept */
 
    if (res == COUP_OK){
 
        /* ---------- sowing ---------- */
        int numSeed = game->plateau[coup];
        int i = coup;
        game->plateau[coup] = 0;                /* the pit is emptied BEFORE sowing */
 
        while (numSeed > 0){
 
            if (game->sens == 0){               /* indices increasing */
                i++;
                if (i > 11) i = 0;
            }
            else {                              /* indices decreasing */
                i--;
                if (i < 0) i = 11;
            }
 
            if (i == coup) continue;            /* starting pit is skipped (12+ seeds) */
 
            game->plateau[i]++;                 /* we add 1 seed */
            numSeed--;
        }
        /* here, i is the pit that received the LAST seed */
 
        if (joueur == 0) game->tour = 1;
        else game->tour = 0;
 
        /* ---------- capture ---------- */
        a_game before = *game;                  /* snapshot: needed to cancel a grand slam */
 
        int capture = 1;
        while (capture){
 
            /* both bounds are needed: going back can leave the board (-1 or 12) */
            int opponent_side = (joueur == 0 && i >= 6 && i <= 11)
                             || (joueur == 1 && i >= 0 && i <= 5);
 
            if (opponent_side && (game->plateau[i] == 2 || game->plateau[i] == 3)){
 
                game->score_joueurs[joueur] += game->plateau[i];
                game->plateau[i] = 0;
 
                if (game->sens == 0) i--;       /* go back against the sowing direction */
                else i++;
            }
            else capture = 0;                   /* first pit that is not 2 or 3: stop */
        }
 
        /* grand slam: capturing the WHOLE opponent row is allowed but captures nothing */
        if (game->score_joueurs[joueur] > before.score_joueurs[joueur]){
 
            int row_empty = 1;
            int start = (joueur == 0) ? 6 : 0;
 
            for (int k = start; k < start + 6; k++){
                if (game->plateau[k] != 0) row_empty = 0;
            }
            if (row_empty) *game = before;
        }
 
        /* ---------- end of game ---------- */
        int nbrSeed0 = 0, nbrSeed1 = 0;         /* seeds left on each side */
 
        for (int k = 0; k < 6; k++) nbrSeed0 += game->plateau[k];
        for (int k = 6; k < 12; k++) nbrSeed1 += game->plateau[k];
 
        if (game->score_joueurs[joueur] >= POINT_GAGNER){
 
            if (joueur == 0) game->statut = GAGNANT_0;
            else game->statut = GAGNANT_1;
        }
        else if (coup_restant(game, game->tour) == 1 || nbrSeed0 + nbrSeed1 <= 3){
 
            /* two possible causes: the player to move has no legal move, OR 3 seeds
             * or fewer remain on the board (this stops endless cycles).
             * In both cases each player keeps the seeds on his own side */
 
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
 
    // check if evryone has at least 1 seed 
 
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
 
    // if not check if the opponent can reach the empty player with at least one seed
    // does a pit reach the opponent's row ? it depends on the sowing direction (sens)
 
    if (joueur == 0 ){
 
        int empty_1 = 0;
        for ( int i =6; i < 12; i++){
 
            if (game->plateau[i] != 0) empty_1 = 1;
 
        }
 
        if (empty_1 == 0) { // dont have seeds so i have to feed him if i cant game is over
 
            int feed = 0;   
 
            for (int i = 0; i < 6; i++){
 
                if (game->sens == 0){
                    // indices increasing: n seeds from pit i reach pit i + n, the row starts at 6
                    if (game->plateau[i] + i >= 6) feed = 1;
                }
                else {
                    // indices decreasing: pit i, i-1, ..., 0 then 11: needs i + 1 seeds to reach pit 11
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
 
        if (empty_0 == 0) { // dont have seeds so i have to feed him if i cant game is over
 
            int feed = 0;   
 
            for (int i = 6; i < 12; i++){
 
                if (game->sens == 0){
                    // indices increasing: reaches pit 12 = pit 0 when i + n >= 12
                    if (game->plateau[i] + i >= 12) feed = 1;
                }
                else {
                    // indices decreasing: needs i - 5 seeds to reach pit 5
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

