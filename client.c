#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/select.h>
#include <errno.h>
#include <string.h>
#include "awale.h"
#include "net.h"
#include "save.h"

/* what the client knows */
/* The server only sends the name of who plays next. To tell the user which pits are his, the
 * client remembers its own name ("OK LOGIN <name>") and the players of each game ("EVT START"
 * for a player, "OK GAMES" for a spectator).
 * player1 (accepted the challenge) owns pits 1-6, player2 owns pits 7-12. */

#define KNOWN_GAMES 16

typedef struct {
    int  id;                              /* 0 = free entry */
    char player1[MAX_USERNAME + 1];
    char player2[MAX_USERNAME + 1];
} known_game_t;

static char         my_name[MAX_USERNAME + 1];
static known_game_t known[KNOWN_GAMES];
static int          next_known = 0;

static void remember_game(int id, const char *player1, const char *player2)
{
    int slot = -1;

    for (int i = 0; i < KNOWN_GAMES; i++) {
        if (known[i].id == id) slot = i;
    }
    if (slot < 0) {                       /* new game: overwrite the oldest entry */
        slot = next_known;
        next_known = (next_known + 1) % KNOWN_GAMES;
    }
    known[slot].id = id;
    snprintf(known[slot].player1, sizeof known[slot].player1, "%s", player1);
    snprintf(known[slot].player2, sizeof known[slot].player2, "%s", player2);
}

static const known_game_t *find_known(int id)
{
    for (int i = 0; i < KNOWN_GAMES; i++) {
        if (known[i].id == id) return &known[i];
    }
    return NULL;
}

/* Called on every line received: remembers the user name and the players of each game. */
static void learn_from(const char *line)
{
    int  id;
    char p1[MAX_LINE], p2[MAX_LINE];

    if (strncmp(line, "OK LOGIN ", 9) == 0) {
        snprintf(my_name, sizeof my_name, "%s", line + 9);
    } else if (sscanf(line, "EVT START %d %16s %16s", &id, p1, p2) == 3) {
        remember_game(id, p1, p2);
    } else if (strncmp(line, "OK GAMES ", 9) == 0) {            /* OK GAMES <n> <id>:<p1>:<p2> ... */
        char copy[MAX_LINE];
        snprintf(copy, sizeof copy, "%s", line + 9);
        strtok(copy, " ");                                       /* skip <n> */
        for (char *entry = strtok(NULL, " "); entry != NULL; entry = strtok(NULL, " ")) {
            if (sscanf(entry, "%d:%16[^:]:%16s", &id, p1, p2) == 3) remember_game(id, p1, p2);
        }
    }
}

/* Draws an "EVT BOARD ..." line as a board (the grid comes from affichage_map in awale.c)
 * and says who owns which pits and whose turn it is. Any other line is printed as it is. */
static void print_board(const char *line)
{
    int id, s1, s2, p[12];
    char turn[MAX_LINE];
    int n = sscanf(line, "EVT BOARD %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %511s",
                   &id, &p[0], &p[1], &p[2], &p[3], &p[4], &p[5],
                   &p[6], &p[7], &p[8], &p[9], &p[10], &p[11], &s1, &s2, turn);
    if (n != 16) {                       /* unexpected line, print it as it is */
        printf("%s\n", line);
        return;
    }

    a_game g = creer_partie(0, 0);
    for (int i = 0; i < 12; i++) g.plateau[i] = p[i];
    g.score_joueurs[0] = s1;
    g.score_joueurs[1] = s2;

    /* affichage_map gives "joueur 1 : ..", the grid (4 lines), "joueur 0 : .." and "tour : joueur N".
     * We keep only the grid and write the rest ourselves (its "tour" line is not the real turn). */
    char text[1024];
    if (affichage_map(&g, text, sizeof text) != 0) { printf("%s\n", line); return; }
    char *grid = strchr(text, '\n');
    char *end  = strstr(text, "joueur 0 :");
    if (grid == NULL || end == NULL || end < grid) { printf("%s\n", line); return; }
    *end = '\0';
    grid++;

    const known_game_t *kg = find_known(id);
    char top[64], bottom[64];
    if (kg != NULL) {
        snprintf(top,    sizeof top,    "%s (cases 7 a 12)", kg->player2);
        snprintf(bottom, sizeof bottom, "%s (cases 1 a 6)",  kg->player1);
    } else {
        snprintf(top,    sizeof top,    "joueur 2 (cases 7 a 12)");
        snprintf(bottom, sizeof bottom, "joueur 1 (cases 1 a 6)");
    }

    printf("--- partie %d ---\n%s : %d points\n%s%s : %d points\n", id, top, s2, grid, bottom, s1);

    int turn_is_me = (my_name[0] != '\0' && strcmp(turn, my_name) == 0);
    printf("Tour de %s", turn);
    if (kg != NULL) {
        if (strcmp(turn, kg->player1) == 0)      printf(" (cases 1 a 6)");
        else if (strcmp(turn, kg->player2) == 0) printf(" (cases 7 a 12)");
    }
    printf("%s\n", turn_is_me ? "  <-- c'est a vous de jouer" : "");
    if (kg != NULL && my_name[0] != '\0') {
        if (strcmp(my_name, kg->player1) == 0)      printf("Vous etes %s : vous jouez les cases 1 a 6\n", my_name);
        else if (strcmp(my_name, kg->player2) == 0) printf("Vous etes %s : vous jouez les cases 7 a 12\n", my_name);
    }
}

/* ./client --replay <file>: replay a saved game offline, no server needed. */
static int replay_file(const char *path)
{
    saved_game_t sg;

    if (save_read(path, &sg) != 0) return 1;
    return save_replay(&sg, stdout, stdin) == 0 ? 0 : 1;
}

int main(int argc, char **argv){

    if (argc == 3 && strcmp(argv[1], "--replay") == 0) return replay_file(argv[2]);

    if (argc != 3) {
        fprintf(stderr, "usage: %s <ip> <port>\n       %s --replay <save_file>\n", argv[0], argv[0]);
        return 1;
    }

    int port = atoi(argv[2]);
    int fd = connect_to_server(argv[1],port);
    if (fd < 0){
        fprintf(stderr, "cannot connect to %s:%d\n", argv[1], port);
        return 1;   
    }

    setvbuf(stdout, NULL, _IOLBF, 0);       /* one line = one write, also when stdout is a pipe */
    printf("connected to %s:%d\n", argv[1], port);  

    line_buf_t lb;
    line_buf_init(&lb);
   
    
    
    while (1) {
        fd_set readfds;
        FD_ZERO(&readfds);                    /* rebuild the set at every turn */
        FD_SET(STDIN_FILENO, &readfds);       /* watch the keyboard */
        FD_SET(fd, &readfds);                 /* watch the socket */

        int maxfd = fd;                       /* the socket fd is bigger than 0 (stdin) */
        int ready = select(maxfd + 1, &readfds, NULL, NULL, NULL);
        if (ready < 0) {
            if (errno == EINTR) continue;     /* interrupted by a signal, try again */
            perror("select");
            break;
        }

        if (FD_ISSET(STDIN_FILENO, &readfds)) {
            char input[MAX_LINE];
            if (fgets(input, sizeof input, stdin) == NULL) {      /* CTRL-D: end of input */
                break;
            }
            input[strcspn(input, "\r\n")] = '\0';                 /* remove the trailing newline */
            if (send_line(fd, input) < 0) {
                printf("cannot send to server\n");
                break;
            }
        }
        if (FD_ISSET(fd, &readfds)) {
            int n = net_read(fd, &lb);
            if (n <= 0) {                         /* 0: server closed, -1: error */
                printf("server disconnected\n");
                break;
            }
            char line[MAX_LINE];
            line_status_t st;
            while ((st = line_buf_next(&lb, line)) != LINE_NONE) {
                if (st == LINE_OK) {
                    learn_from(line);
                    if (strncmp(line, "EVT BOARD ", 10) == 0) print_board(line);
                    else printf("%s\n", line);
                }
            }   
        }
    }
    close(fd);
    return 0;

}