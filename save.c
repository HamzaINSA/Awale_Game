#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include "awale.h"
#include "save.h"

int save_format(const saved_game_t *sg, char *out, size_t size)
{
    if (sg->nb_moves < 0 || sg->nb_moves > MAX_MOVES) return -1;

    int n = snprintf(out, size,
                     "AWALE-SAVE 1\ngame %d\nplayer1 %s\nplayer2 %s\nfirst %d\nmoves",
                     sg->game_id, sg->player1, sg->player2, sg->first);
    if (n < 0 || (size_t) n >= size) return -1;
    size_t pos = (size_t) n;

    for (int i = 0; i < sg->nb_moves; i++) {
        n = snprintf(out + pos, size - pos, " %d", sg->moves[i]);
        if (n < 0 || (size_t) n >= size - pos) return -1;
        pos += (size_t) n;
    }
    n = snprintf(out + pos, size - pos, "\nscore %d %d\nresult %s\n", sg->score1, sg->score2, sg->result);
    if (n < 0 || (size_t) n >= size - pos) return -1;
    return 0;
}

/* The next line of *text (without its '\n') copied into `line`; 0 if there is none. */
static int next_line(const char **text, char *line, size_t size)
{
    if (**text == '\0') return 0;
    const char *end = strchr(*text, '\n');
    size_t len = end ? (size_t) (end - *text) : strlen(*text);
    if (len >= size) return 0;
    memcpy(line, *text, len);
    line[len] = '\0';
    *text += len + (end ? 1 : 0);
    return 1;
}

/* "<key> <value>": 1 and a pointer to the value if `line` starts with the key and one space. */
static const char *value_of(const char *line, const char *key)
{
    size_t k = strlen(key);
    if (strncmp(line, key, k) != 0 || line[k] != ' ') return NULL;
    return line + k + 1;
}

int save_parse(const char *text, saved_game_t *sg)
{
    char line[SAVE_TEXT_SIZE];
    const char *v;
    char extra;

    memset(sg, 0, sizeof *sg);
    if (!next_line(&text, line, sizeof line) || strcmp(line, "AWALE-SAVE 1") != 0) return -1;

    if (!next_line(&text, line, sizeof line) || (v = value_of(line, "game")) == NULL) return -1;
    if (sscanf(v, "%d %c", &sg->game_id, &extra) != 1 || sg->game_id < 1) return -1;

    if (!next_line(&text, line, sizeof line) || (v = value_of(line, "player1")) == NULL) return -1;
    if (!is_valid_username(v)) return -1;
    snprintf(sg->player1, sizeof sg->player1, "%s", v);

    if (!next_line(&text, line, sizeof line) || (v = value_of(line, "player2")) == NULL) return -1;
    if (!is_valid_username(v)) return -1;
    snprintf(sg->player2, sizeof sg->player2, "%s", v);

    if (!next_line(&text, line, sizeof line) || (v = value_of(line, "first")) == NULL) return -1;
    if (sscanf(v, "%d %c", &sg->first, &extra) != 1 || (sg->first != 0 && sg->first != 1)) return -1;

    if (!next_line(&text, line, sizeof line)) return -1;
    if (strcmp(line, "moves") != 0) {                         /* "moves" alone = a game with no move */
        if ((v = value_of(line, "moves")) == NULL) return -1;
        while (*v != '\0') {
            char *end;
            long pit = strtol(v, &end, 10);
            if (end == v || pit < 1 || pit > 12 || sg->nb_moves >= MAX_MOVES) return -1;
            sg->moves[sg->nb_moves++] = (int) pit;
            if (*end != '\0' && *end != ' ') return -1;
            v = (*end == ' ') ? end + 1 : end;
        }
    }

    if (!next_line(&text, line, sizeof line) || (v = value_of(line, "score")) == NULL) return -1;
    if (sscanf(v, "%d %d %c", &sg->score1, &sg->score2, &extra) != 2 || sg->score1 < 0 || sg->score2 < 0) return -1;

    if (!next_line(&text, line, sizeof line) || (v = value_of(line, "result")) == NULL) return -1;
    if (strlen(v) >= sizeof sg->result) return -1;
    if (strcmp(v, "DRAW") != 0) {
        if (strncmp(v, "WIN ", 4) != 0) return -1;
        if (strcmp(v + 4, sg->player1) != 0 && strcmp(v + 4, sg->player2) != 0) return -1;
    }
    snprintf(sg->result, sizeof sg->result, "%s", v);

    return *text == '\0' ? 0 : -1;                            /* nothing after the last line */
}

int save_write(const char *dir, const saved_game_t *sg, char *path, size_t path_size)
{
    char text[SAVE_TEXT_SIZE];
    char stamp[32];
    time_t now = time(NULL);
    struct tm tmv;

    if (save_format(sg, text, sizeof text) != 0) return -1;

    if (mkdir(dir, 0755) != 0 && errno != EEXIST) { perror("mkdir"); return -1; }

    localtime_r(&now, &tmv);
    strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", &tmv);
    int n = snprintf(path, path_size, "%s/game_%s_%d.txt", dir, stamp, sg->game_id);
    if (n < 0 || (size_t) n >= path_size) return -1;

    FILE *f = fopen(path, "wx");                              /* "x": never overwrite */
    if (f == NULL) { perror(path); return -1; }
    int ok = fputs(text, f) >= 0;
    if (fclose(f) != 0) ok = 0;
    if (!ok) { perror(path); return -1; }
    return 0;
}

int save_read(const char *path, saved_game_t *sg)
{
    char text[SAVE_TEXT_SIZE];
    FILE *f = fopen(path, "r");
    if (f == NULL) { perror(path); return -1; }

    size_t len = fread(text, 1, sizeof text - 1, f);
    int too_big = !feof(f);                                   /* the file did not fit */
    fclose(f);
    text[len] = '\0';
    if (too_big || save_parse(text, sg) != 0) {
        fprintf(stderr, "%s: not a valid save file\n", path);
        return -1;
    }
    return 0;
}

int save_replay(const saved_game_t *sg, FILE *out, FILE *in)
{
    a_game g = creer_partie(sg->first, 0);
    char board[1024];
    char wait[64];

    fprintf(out, "Game %d: %s (pits 1-6) against %s (pits 7-12), %s starts, %d moves\n",
            sg->game_id, sg->player1, sg->player2, sg->first == 0 ? sg->player1 : sg->player2, sg->nb_moves);

    for (int i = 0; i < sg->nb_moves; i++) {
        int player = g.tour;
        RESULTAT_COUP res = jouer_coup(&g, player, sg->moves[i] - 1);
        if (res != COUP_OK) {
            fprintf(out, "Corrupted save: move %d (pit %d) is not legal (code %d)\n", i + 1, sg->moves[i], (int) res);
            return -1;
        }
        if (affichage_map(&g, board, sizeof board) != 0) return -1;
        fprintf(out, "\n--- move %d/%d: %s plays pit %d ---\n%s\n", i + 1, sg->nb_moves,
                player == 0 ? sg->player1 : sg->player2, sg->moves[i], board);
        if (in != NULL && i + 1 < sg->nb_moves) {
            fprintf(out, "(Enter = next move)\n");
            fflush(out);
            if (fgets(wait, sizeof wait, in) == NULL) in = NULL;        /* end of input: play on */
        }
    }

    if (g.score_joueurs[0] != sg->score1 || g.score_joueurs[1] != sg->score2) {
        fprintf(out, "Corrupted save: replay gives %d-%d, the file says %d-%d\n",
                g.score_joueurs[0], g.score_joueurs[1], sg->score1, sg->score2);
        return -1;
    }
    char expected[MAX_USERNAME + 8];
    if (g.statut == GAGNANT_0)      snprintf(expected, sizeof expected, "WIN %s", sg->player1);
    else if (g.statut == GAGNANT_1) snprintf(expected, sizeof expected, "WIN %s", sg->player2);
    else if (g.statut == EGALITE)   snprintf(expected, sizeof expected, "DRAW");
    else {
        fprintf(out, "Corrupted save: the game is not finished after the last move\n");
        return -1;
    }
    if (strcmp(expected, sg->result) != 0) {
        fprintf(out, "Corrupted save: replay gives '%s', the file says '%s'\n", expected, sg->result);
        return -1;
    }
    fprintf(out, "\nEnd of the game: %d-%d, %s\n", sg->score1, sg->score2, sg->result);
    return 0;
}
