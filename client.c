#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/select.h>
#include <errno.h>
#include <string.h>
#include "awale.h"
#include "net.h"
#include "save.h"

/* Affiche une ligne "EVT BOARD ..." sous forme de plateau (réutilise affichage_map de awale.c). */
static void print_board(const char *line)
{
    int id, s1, s2, p[12];
    char turn[MAX_LINE];
    int n = sscanf(line, "EVT BOARD %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %511s",
                   &id, &p[0], &p[1], &p[2], &p[3], &p[4], &p[5],
                   &p[6], &p[7], &p[8], &p[9], &p[10], &p[11], &s1, &s2, turn);
    if (n != 16) {                       /* ligne inattendue : on l'affiche telle quelle */
        printf("%s\n", line);
        return;
    }

    a_game g = creer_partie(0, 0);
    for (int i = 0; i < 12; i++) g.plateau[i] = p[i];
    g.score_joueurs[0] = s1;
    g.score_joueurs[1] = s2;

    char text[1024];
    if (affichage_map(&g, text, sizeof text) != 0) {
        printf("%s\n", line);
        return;
    }
    printf("--- partie %d ---\n%s\nTour de %s\n", id, text, turn);
}

/* ./client --replay <file>: replays a saved game offline (no server needed). */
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

    printf("connected to %s:%d\n", argv[1], port);  

    line_buf_t lb;
    line_buf_init(&lb);
   
    
    
    while (1) {
        fd_set readfds;
        FD_ZERO(&readfds);                    /* 1. vider l'ensemble */
        FD_SET(STDIN_FILENO, &readfds);       /* 2. surveiller le clavier */
        FD_SET(fd, &readfds);                 /*    surveiller la socket */

        int maxfd = fd;                       /* fd (socket) > 0 (stdin) */
        int ready = select(maxfd + 1, &readfds, NULL, NULL, NULL);
        if (ready < 0) {
            if (errno == EINTR) continue;     /* interrompu par un signal : on recommence */
            perror("select");
            break;
        }

        if (FD_ISSET(STDIN_FILENO, &readfds)) {
            char input[MAX_LINE];
            if (fgets(input, sizeof input, stdin) == NULL) {      /* CTRL-D : fin de l'entrée */
                break;
            }
            input[strcspn(input, "\r\n")] = '\0';                 /* retire le \n de la fin */
            if (send_line(fd, input) < 0) {
                printf("cannot send to server\n");
                break;
            }
        }
        if (FD_ISSET(fd, &readfds)) {
            int n = net_read(fd, &lb);
            if (n <= 0) {                         /* 0 = serveur fermé, -1 = erreur */
                printf("server disconnected\n");
                break;
            }
            char line[MAX_LINE];
            line_status_t st;
            while ((st = line_buf_next(&lb, line)) != LINE_NONE) {
                if (st == LINE_OK) {
                    if (strncmp(line, "EVT BOARD ", 10) == 0) print_board(line);
                    else printf("%s\n", line);
                }
            }   
        }
    }
    close(fd);
    return 0;

}