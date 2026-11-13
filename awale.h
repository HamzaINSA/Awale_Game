#ifndef AWALE_H
#define AWALE_H

#include <stddef.h>
#include <stdio.h>

#define NOMBRE_CASE 12
#define GRAINE_DEPART 4
#define POINT_GAGNER 25

typedef enum  {

    EN_COURS,
    EGALITE,
    GAGNANT_0, // player 0 wins
    GAGNANT_1 // player 1 wins

} STATUT_GAGNANT;

typedef enum {
    COUP_OK = 0,               // move can be played
    ERR_PAS_TON_TOUR = 301,    // not your turn
    ERR_CASE_HORS_LIMITES = 302,// pit out of range (0-11)
    ERR_CASE_PAS_A_TOI = 303,  // this pit is not yours
    ERR_CASE_VIDE = 304,       // pit is empty
    ERR_COUP_ILLEGAL = 305,  // illegal move (would starve the opponent)
    ERR_PARTIE_TERMINEE = 306 // game is over
    
} RESULTAT_COUP;



typedef struct  {

    int plateau[NOMBRE_CASE] ; // player 0 owns pits 0-5, player 1 owns pits 6-11
    int score_joueurs[2];
    int tour; // who plays next, 0 or 1
    STATUT_GAGNANT statut; 
    int sens; // 0: indices go up, 1: indices go down

}a_game ;



a_game creer_partie(int starting_player,int gameSens); // new game, both arguments are 0 or 1

RESULTAT_COUP tester_coup(const a_game *game,int joueur, int coup); // 0 if the move can be played, else an error code (301-305). Pits are 0-11

RESULTAT_COUP jouer_coup(a_game *game,int joueur, int coup); // plays the move and updates board, scores, turn and status. On an error the game is left untouched

int coup_restant(const a_game *game, int joueur); // 1 if the player has no move at all (empty side, or opponent empty and nothing can feed him), else 0

int affichage_map(const a_game *game, char* buffer, size_t taille); // writes the board as text in buffer, 0 if it fits, 1 if not

#endif
// game rules only, no network code in this file


