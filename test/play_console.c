/* play_console.c - throwaway console front-end: plays ONE full game with the engine.
 *
 *   gcc -Wall -Wextra -o play_console play_console.c awale.c
 *   ./play_console              the two players type a pit number (1-12) in turn
 *   ./play_console --auto [N]   random legal moves until the game ends (seed N)
 *
 * Pits are typed with the PROTOCOL numbering (1-12); the only conversion to the
 * engine numbering (0-11) is the `pit - 1` below.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "awale.h"

static void print_board(const a_game *game)
{
    char buffer[512];

    if (affichage_map(game, buffer, sizeof buffer) == 0) printf("%s\n", buffer);
    else printf("(affichage impossible)\n");
}

static void print_result(const a_game *game, int moves)
{
    printf("\n=== partie terminee apres %d coups ===\n", moves);
    print_board(game);
    printf("scores : joueur 0 = %d, joueur 1 = %d\n", game->score_joueurs[0], game->score_joueurs[1]);
    if (game->statut == GAGNANT_0) printf("resultat : joueur 0 gagne\n");
    else if (game->statut == GAGNANT_1) printf("resultat : joueur 1 gagne\n");
    else printf("resultat : egalite\n");
}

/* picks a random legal pit (0-11) for the player to move, -1 if there is none */
static int random_legal_pit(const a_game *game)
{
    int legal[NOMBRE_CASE], count = 0;

    for (int pit = 0; pit < NOMBRE_CASE; pit++) {
        if (tester_coup(game, game->tour, pit) == COUP_OK) legal[count++] = pit;
    }
    return count == 0 ? -1 : legal[rand() % count];
}

int main(int argc, char **argv)
{
    int automatic = (argc > 1 && strcmp(argv[1], "--auto") == 0);
    a_game game = creer_partie(0, 0);          /* player 0 starts, sens 0 */
    int moves = 0;
    char line[64];

    if (automatic) srand(argc > 2 ? (unsigned) atoi(argv[2]) : 1u);

    while (game.statut == EN_COURS) {
        int pit;

        if (automatic) {
            pit = random_legal_pit(&game);
            if (pit < 0) { printf("BUG: partie en cours mais aucun coup legal\n"); return 1; }
            printf("coup %3d : joueur %d joue la case %d\n", moves + 1, game.tour, pit + 1);
        } else {
            print_board(&game);
            printf("\njoueur %d, case a jouer (1-12, q pour quitter) : ", game.tour);
            fflush(stdout);
            if (fgets(line, sizeof line, stdin) == NULL || line[0] == 'q') { printf("\nabandon\n"); return 0; }

            char *end;
            long typed = strtol(line, &end, 10);
            if (end == line) { printf("entree invalide : tape un nombre de 1 a 12\n\n"); continue; }
            pit = (int) typed - 1;             /* protocol numbering -> engine numbering */
        }

        RESULTAT_COUP result = jouer_coup(&game, game.tour, pit);
        if (result != COUP_OK) {
            printf("coup refuse (code %d)\n\n", result);
            if (automatic) return 1;           /* the engine accepted it in tester_coup: that would be a bug */
            continue;
        }
        moves++;
        if (!automatic) printf("\n");
    }

    print_result(&game, moves);
    return 0;
}