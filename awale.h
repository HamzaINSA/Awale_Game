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
    GAGNANT_0, // le joueur 0 gagne
    GAGNANT_1 // le joueur 1 gagne

} STATUT_GAGNANT;

typedef enum {
    COUP_OK = 0,               // you can play it
    ERR_PAS_TON_TOUR = 301,    // not your turn
    ERR_CASE_HORS_LIMITES = 302,// pit out of range (0-11)
    ERR_CASE_PAS_A_TOI = 303,  // this pit is not yours
    ERR_CASE_VIDE = 304,       // pit is empty
    ERR_COUP_ILLEGAL = 305,  // illegal move (would starve the opponent)
    ERR_PARTIE_TERMINEE = 306 // the game is over
    
} RESULTAT_COUP;



typedef struct  {

    int plateau[NOMBRE_CASE] ; // joueur 0 = cases 0 à 5, joueur 1 = cases 6 à 11
    int score_joueurs[2];
    int tour; // 0 ou 1
    STATUT_GAGNANT statut; 
    int sens; // 0 pour le sens horaire ou 1 pour l'anti-horaire

}a_game ;



a_game creer_partie(int starting_player,int gameSens); // creer une partie et renvoi la structure a_game

RESULTAT_COUP tester_coup(const a_game *game,int joueur, int coup); // le coup va de 0 a 11,teste si un coup est jouable avant de reellement le jouer : 0 pour succes ou autre selon s il y a une erreur de 301 a 305

RESULTAT_COUP jouer_coup(a_game *game,int joueur, int coup); // le coup va de 0 a 11, on renvoi un code si COUP_OK : le plateau, les scores, le tour et le statut sont mis à jour. sinon Si le code retourné est une erreur : la partie n’est pas modifiée du tout.

int coup_restant(const a_game *game, int joueur); // renvoi un boolean pour savoir si un joeur a un coup a faire encore ou pas

int affichage_map(const a_game *game, char* buffer, size_t taille); // produit l affichage de la map actuelle ecrit dans buffet et renvoi 0 si ok sinon 1

#endif
// set up of the game rules with no linked with the server


