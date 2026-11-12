#include <errno.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include "client_mgr.h"
#include "net.h"
#include "protocol.h"
#include "game_mgr.h"
#include "save.h"
#include "elo.h"

#define DEFAULT_PORT 9999

/* The reply to LIST must fit in ONE line. Worst case:
 * "OK LIST " + count + MAX_CLIENTS * (" " + name + ":" + "FREE").
 * If you raise MAX_CLIENTS or MAX_USERNAME too much, this line stops compiling. */
typedef char list_fits_in_one_line[(8 + 3 + MAX_CLIENTS * (1 + MAX_USERNAME + 1 + 4) < MAX_LINE) ? 1 : -1];

typedef struct {
    client_table_t clients;
    int            listen_fd;
    game_table_t   games;
    const char    *save_dir;            /* where finished games are saved */
    rating_table_t ratings;             /* Elo ratings, kept in <save_dir>/ratings.txt */
    char           ratings_path[300];
} server_t;

static volatile sig_atomic_t running = 1;       /* set to 0 by CTRL-C */

static void on_stop_signal(int sig)
{
    (void) sig;
    running = 0;
}

static void clear_challenges(server_t *s, client_t *c){

    if (c->challenged_by != -1) s->clients.slots[c->challenged_by].challenge_target = -1;
    if (c->challenge_target != -1) s->clients.slots[c->challenge_target].challenged_by = -1;
    c->challenged_by = -1;
    c->challenge_target = -1;
}

static void log_msg(const char *format, ...)
{
    va_list args;

    printf("[server] ");
    va_start(args, format);
    vprintf(format, args);
    va_end(args);
    printf("\n");
    fflush(stdout);
}

/* ---------------------------------------------------------------- sending --- */

/* Sends one line to `c`. If the write fails, the client is only MARKED dead:
 * it is removed later by sweep_dead(), never while we are iterating the table. */
static void send_to(client_t *c, const char *line)
{
    if (c->dead) return;
    if (send_line(c->fd, line) < 0) c->dead = 1;
}

static void reply_error(client_t *c, int code)
{
    char line[MAX_LINE];

    format_error(line, sizeof line, code);
    send_to(c, line);
}

/* Sends `line` to every logged-in client except `except` (may be NULL). */
static void broadcast_except(server_t *s, const client_t *except, const char *line)
{
    for (int i = 0; i < MAX_CLIENTS; i++) {
        client_t *c = &s->clients.slots[i];
        if ((c->state == CS_LOGGED_IN || c->state == CS_IN_GAME) && !c->dead && c != except) send_to(c, line);
    }
}

/* --------------------------------------------------------------- commands --- */

typedef void (*handler_t)(server_t *s, client_t *c, int argc, char **argv);

typedef struct {
    const char *verb;
    unsigned    states;         /* bit mask of the states in which the command is allowed */
    int         min_args;
    int         max_args;
    int         free_text;      /* 1: the last argument keeps the rest of the line (MSG...) */
    handler_t   handler;
} command_def_t;

#define IN_STATE(st) (1u << (st))

static void cmd_login(server_t *s, client_t *c, int argc, char **argv)
{
    char line[MAX_LINE];
    (void) argc;

    if (!is_valid_username(argv[0])) { reply_error(c, PERR_INVALID_USERNAME); return; }
    if (clients_find_by_name(&s->clients, argv[0]) != NULL) { reply_error(c, PERR_USERNAME_TAKEN); return; }

    snprintf(c->name, sizeof c->name, "%s", argv[0]);
    c->state = CS_LOGGED_IN;
    log_msg("fd %d logged in as %s", c->fd, c->name);

    snprintf(line, sizeof line, "OK LOGIN %s", c->name);
    send_to(c, line);

    snprintf(line, sizeof line, "EVT JOIN %s", c->name);
    broadcast_except(s, c, line);
}

static void cmd_list(server_t *s, client_t *c, int argc, char **argv)
{
    char   line[MAX_LINE];
    size_t pos;
    (void) argc;
    (void) argv;

    pos = (size_t) snprintf(line, sizeof line, "OK LIST %d", clients_count_logged_in(&s->clients));

    for (int i = 0; i < MAX_CLIENTS; i++) {
        const client_t *other = &s->clients.slots[i];
        if ((other->state != CS_LOGGED_IN && other->state != CS_IN_GAME) || other->dead) continue;

        int n = snprintf(line + pos, sizeof line - pos, " %s:%s", other->name,
                         other->state == CS_IN_GAME ? "BUSY" : "FREE");
        if (n < 0 || (size_t) n >= sizeof line - pos) {     /* cannot happen: see list_fits_in_one_line */
            reply_error(c, PERR_MALFORMED);
            return;
        }
        pos += (size_t) n;
    }
    send_to(c, line);
}

static void cmd_who(server_t *s, client_t *c, int argc, char **argv)
{
    char line[MAX_LINE];
    (void) s;
    (void) argc;
    (void) argv;

    snprintf(line, sizeof line, "OK WHO %s %s", c->name, c->state == CS_IN_GAME ? "IN_GAME" : "LOGGED_IN");
    send_to(c, line);
}

static void cmd_quit(server_t *s, client_t *c, int argc, char **argv)
{
    (void) s;
    (void) argc;
    (void) argv;

    send_to(c, "OK BYE");
    c->dead = 1;                /* swept after the loop: EVT LEFT is sent there */
}

/* MSG <username> <text>: private message, in the lobby or during a game. The text is NEVER logged. */
static void cmd_msg(server_t *s, client_t *c, int argc, char **argv)
{
    if (argc < 2 || !is_valid_text(argv[1])) { reply_error(c, PERR_INVALID_ARGUMENT); return; }

    client_t *target = clients_find_by_name(&s->clients, argv[0]);
    if (target == NULL) { reply_error(c, PERR_NO_SUCH_USER); return; }
    if (target == c)    { reply_error(c, PERR_INVALID_ARGUMENT); return; }      /* no message to yourself */

    char line[MAX_LINE];
    if (format_msg_evt(line, sizeof line, c->name, argv[1]) != 0) { reply_error(c, PERR_INVALID_ARGUMENT); return; }

    snprintf(line, sizeof line, "OK MSG %s", target->name);
    send_to(c, line);
    format_msg_evt(line, sizeof line, c->name, argv[1]);
    send_to(target, line);
}

/* BIO ADD <text> | BIO CLEAR | BIO GET <username>. A bio is NEVER logged. */
static void cmd_bio(server_t *s, client_t *c, int argc, char **argv)
{
    char line[MAX_LINE];

    if (strcasecmp(argv[0], "ADD") == 0) {
        if (argc < 2 || !is_valid_bio_line(argv[1])) { reply_error(c, PERR_INVALID_ARGUMENT); return; }
        if (c->bio_count >= MAX_BIO_LINES)           { reply_error(c, PERR_BIO_FULL); return; }
        snprintf(c->bio[c->bio_count], sizeof c->bio[0], "%s", argv[1]);
        c->bio_count++;
        snprintf(line, sizeof line, "OK BIO %d", c->bio_count);
        send_to(c, line);
    } else if (strcasecmp(argv[0], "CLEAR") == 0) {
        if (argc != 1) { reply_error(c, PERR_MALFORMED); return; }
        c->bio_count = 0;
        send_to(c, "OK BIO 0");
    } else if (strcasecmp(argv[0], "GET") == 0) {
        if (argc != 2 || strchr(argv[1], ' ') != NULL) { reply_error(c, PERR_MALFORMED); return; }
        const client_t *target = clients_find_by_name(&s->clients, argv[1]);
        if (target == NULL) { reply_error(c, PERR_NO_SUCH_USER); return; }
        if (format_bio(line, sizeof line, target->name, target->bio_count, target->bio) != 0) {
            reply_error(c, PERR_MALFORMED);                     /* cannot happen: see test_protocol */
            return;
        }
        send_to(c, line);
    } else {
        reply_error(c, PERR_MALFORMED);
    }
}

static void cmd_challenge(server_t *s, client_t *c, int argc, char **argv){

    (void) argc; 
    client_t * challenger =  clients_find_by_name(&s->clients, argv[0]);
    if ( challenger == NULL ) { reply_error(c, PERR_NO_SUCH_USER); return; }
    
    if (challenger == c)      { reply_error(c, PERR_CANNOT_CHALLENGE_YOURSELF); return; }
    
    if (c->challenge_target != -1) { reply_error(c, PERR_ALREADY_PENDING_CHALLENGE); return;}

    if (challenger->game_id != -1) { reply_error(c, PERR_TARGET_IN_GAME); return;}
    
    if (challenger->challenged_by != -1) { reply_error(c, PERR_TARGET_ALREADY_PENDING_CHALLENGE); return;}


    // enregistrer le defi des 2 cotes
    
    c->challenge_target = (int)(challenger - s->clients.slots);     /* the caller remembers who it challenged */
    challenger->challenged_by = (int)(c - s->clients.slots);        /* the target remembers who challenged it */


    char line_target[MAX_LINE];
    char line_challenger[MAX_LINE];

    snprintf(line_target, sizeof line_target, "OK CHALLENGE %s", challenger->name);
    send_to(c , line_target);

    format_challenge_evt(line_challenger, sizeof line_challenger, c->name);
    send_to(challenger , line_challenger);

}

void cmd_accept(server_t *s, client_t *c, int argc, char **argv){

    (void) argc;
    (void) argv;

    if (c->challenged_by == -1) { reply_error(c, PERR_NO_PENDING_CHALLENGE); return; }

    // on retrouve le client
    client_t *challenger = &s->clients.slots[c->challenged_by];

    int first_player = rand() % 2;
    game_t * newGame = games_create(&s->games, c, challenger, first_player);
    if (newGame == NULL) {reply_error(c, PERR_SERVER_FULL); return;}

    c->state = CS_IN_GAME;
    c->watching = -1;                    /* a player does not spectate */
    c->game_id = newGame->game_id;
    c->challenged_by = -1;

    challenger->state = CS_IN_GAME;
    challenger->watching = -1;
    challenger->game_id = newGame->game_id;
    challenger->challenge_target = -1;

    clear_challenges(s,c);
    clear_challenges(s,challenger);

    char line_accept[MAX_LINE];

    snprintf(line_accept, sizeof line_accept, "OK ACCEPT %d", newGame->game_id);
    send_to(c, line_accept);

    char line_start[MAX_LINE];



    if ( first_player == 0 ) format_start(line_start, sizeof line_start, newGame->game_id, c->name, challenger->name, c->name);
    else format_start(line_start, sizeof line_start, newGame->game_id, c->name, challenger->name, challenger->name);

    send_to(c, line_start);
    send_to(challenger, line_start);

    char line_board[MAX_LINE];
    if( first_player == 0) format_board(line_board, sizeof line_board, newGame->game_id, newGame->game.plateau, newGame->game.score_joueurs[0], newGame->game.score_joueurs[1], c->name);
    else format_board(line_board, sizeof line_board, newGame->game_id, newGame->game.plateau, newGame->game.score_joueurs[0], newGame->game.score_joueurs[1], challenger->name);

    send_to(c,line_board);
    send_to(challenger, line_board);
    

}

void cmd_refuse(server_t *s, client_t *c, int argc, char **argv){

    (void) argc;
    (void) argv;

    if (c->challenged_by == -1) { reply_error(c,PERR_NO_PENDING_CHALLENGE);return;}

    client_t *challenger = &s->clients.slots[c->challenged_by];
    send_to(c, "OK REFUSE");

    char line_refuse[MAX_LINE];
    format_refused_evt(line_refuse, sizeof line_refuse, c->name);
    send_to(challenger, line_refuse);

    c->challenged_by = -1;
    challenger->challenge_target = -1;

}

/* ------------------------------------------------------------------ MOVE --- */

/* Sends the current board (EVT BOARD) to both players of `g`.
 * joueur1 owns pits 1-6 (plateau[0..5]) and is player 0 of the engine, joueur2 the other. */
/* The EVT BOARD line of game g (who plays next is named in it). 0 if it fits, -1 else. */
static int board_line(const game_t *g, char *line, size_t size)
{
    const char *turn = (g->game.tour == 0) ? g->joueur1->name : g->joueur2->name;

    return format_board(line, size, g->game_id, g->game.plateau,
                        g->game.score_joueurs[0], g->game.score_joueurs[1], turn);
}

/* Sends `line` to the two players of g AND to everybody who watches it. */
static void send_to_game(server_t *s, game_t *g, const char *line)
{
    send_to(g->joueur1, line);
    send_to(g->joueur2, line);
    for (int i = 0; i < MAX_CLIENTS; i++) {
        client_t *c = &s->clients.slots[i];
        if (c->state != CS_FREE && !c->dead && c->watching == g->game_id) send_to(c, line);
    }
}

/* The game is over: its spectators stop watching it. */
static void stop_watching(server_t *s, int game_id)
{
    for (int i = 0; i < MAX_CLIENTS; i++) {
        client_t *c = &s->clients.slots[i];
        if (c->state != CS_FREE && c->watching == game_id) c->watching = -1;
    }
}

/* 1 if `c` may watch game g: he is not a player, and for each player the private mode is off or
 * `c` is in his friend list. */
static int can_watch(const game_t *g, const client_t *c)
{
    if (c == g->joueur1 || c == g->joueur2) return 0;
    if (g->joueur1->is_private && !client_has_friend(g->joueur1, c->name)) return 0;
    if (g->joueur2->is_private && !client_has_friend(g->joueur2, c->name)) return 0;
    return 1;
}

/* After a change of private mode or friend list: the spectators of g who may no longer watch it
 * are removed and told with EVT UNWATCH <game_id>. */
static void kick_spectators(server_t *s, const game_t *g)
{
    char line[MAX_LINE];

    snprintf(line, sizeof line, "EVT UNWATCH %d", g->game_id);
    for (int i = 0; i < MAX_CLIENTS; i++) {
        client_t *c = &s->clients.slots[i];
        if (c->state == CS_FREE || c->dead || c->watching != g->game_id) continue;
        if (!can_watch(g, c)) {
            c->watching = -1;
            send_to(c, line);
        }
    }
}

static void send_board(server_t *s, game_t *g)
{
    char line[MAX_LINE];

    if (board_line(g, line, sizeof line) < 0) return;
    send_to_game(s, g, line);
}

/* Writes a finished game (not an aborted one) in the save directory. A failure only goes to the log. */
static void save_finished_game(const server_t *s, const game_t *g, const char *result)
{
    if (g->joueur1->is_private || g->joueur2->is_private) {
        log_msg("game %d: private, not saved", g->game_id);
        return;
    }
    if (g->moves_overflow) {
        log_msg("game %d: more than %d moves, not saved", g->game_id, MAX_MOVES);
        return;
    }

    saved_game_t sg;
    char         path[256];

    memset(&sg, 0, sizeof sg);
    sg.game_id  = g->game_id;
    snprintf(sg.player1, sizeof sg.player1, "%s", g->joueur1->name);
    snprintf(sg.player2, sizeof sg.player2, "%s", g->joueur2->name);
    sg.first    = g->starting_player;
    sg.nb_moves = g->nb_moves;
    memcpy(sg.moves, g->moves, sizeof(int) * (size_t) g->nb_moves);
    sg.score1   = g->game.score_joueurs[0];
    sg.score2   = g->game.score_joueurs[1];
    snprintf(sg.result, sizeof sg.result, "%s", result);

    if (save_write(s->save_dir, &sg, path, sizeof path) == 0) log_msg("game %d saved in %s", g->game_id, path);
    else                                                       log_msg("game %d: could not be saved", g->game_id);
}

/* Elo: rates a finished game (not an aborted one) and keeps the file up to date.
 * Returns 1 and the old/new rating of each player if the game was rated, else 0. */
static int rate_finished_game(server_t *s, const game_t *g, int *old_1, int *new_1, int *old_2, int *new_2)
{
    int result = (g->game.statut == GAGNANT_0) ? 1 : (g->game.statut == GAGNANT_1) ? -1 : 0;

    if (ratings_record(&s->ratings, g->joueur1->name, g->joueur2->name, result, old_1, new_1, old_2, new_2) != 0) {
        log_msg("game %d: ratings table full, not rated", g->game_id);
        return 0;
    }
    mkdir(s->save_dir, 0755);                       /* the directory may not exist yet (fails harmlessly if it does) */
    if (ratings_save(&s->ratings, s->ratings_path) != 0) log_msg("game %d: ratings file could not be written", g->game_id);
    return 1;
}

static void end_game(server_t *s, game_t *g)
{
    int old_1 = 0, new_1 = 0, old_2 = 0, new_2 = 0;
    char result[MAX_USERNAME + 8];
    char line[MAX_LINE];

    if (g->game.statut == GAGNANT_0)      snprintf(result, sizeof result, "WIN %s", g->joueur1->name);
    else if (g->game.statut == GAGNANT_1) snprintf(result, sizeof result, "WIN %s", g->joueur2->name);
    else                                  snprintf(result, sizeof result, "DRAW");

    save_finished_game(s, g, result);       /* before EVT OVER: the file exists when players hear the end */
    int rated = rate_finished_game(s, g, &old_1, &new_1, &old_2, &new_2);

    if (format_over(line, sizeof line, g->game_id,
                    g->game.score_joueurs[0], g->game.score_joueurs[1], result) == 0) {
        send_to_game(s, g, line);
    }
    if (rated) {                                    /* each player hears his own change */
        snprintf(line, sizeof line, "EVT RATING %d %d %d", g->game_id, old_1, new_1);
        send_to(g->joueur1, line);
        snprintf(line, sizeof line, "EVT RATING %d %d %d", g->game_id, old_2, new_2);
        send_to(g->joueur2, line);
    }

    g->joueur1->state = CS_LOGGED_IN;
    g->joueur1->game_id = -1;
    g->joueur2->state = CS_LOGGED_IN;
    g->joueur2->game_id = -1;
    stop_watching(s, g->game_id);
    game_release(g);                     /* must come last: it forgets the two players */
}

static void cmd_move(server_t *s, client_t *c, int argc, char **argv)
{
    (void) argc;

    /* 1. the pit: a whole number and nothing else ("abc" or "3x" is malformed, not pit 0) */
    char *end;
    long  pit = strtol(argv[0], &end, 10);
    if (*end != '\0') { reply_error(c, PERR_MALFORMED); return; }
    if (pit < 1 || pit > 12) { reply_error(c, PERR_PIT_OUT_OF_RANGE); return; }

    /* 2. the game and my number in it (the state CS_IN_GAME guarantees that both exist) */
    game_t *g = game_find_by_id(&s->games, c->game_id);
    if (g == NULL) { reply_error(c, PERR_NOT_IN_GAME); return; }
    int player = (c == g->joueur1) ? 0 : 1;

    /* 3. the engine checks turn, ownership, empty pit, starvation. The protocol numbers the
     *    pits 1-12, the engine 0-11: hence the "- 1". On error the game is left untouched.
     *    The engine codes 301-305 are the protocol codes: no translation needed. */
    RESULTAT_COUP res = jouer_coup(&g->game, player, (int) pit - 1);
    if (res != COUP_OK) { reply_error(c, (int) res); return; }

    /* 4. success: OK to the mover, then the new board to both players */
    char line[MAX_LINE];
    snprintf(line, sizeof line, "OK MOVE %ld", pit);
    send_to(c, line);
    game_record_move(g, (int) pit);
    send_board(s, g);

    /* 5. the move may have ended the game */
    if (g->game.statut != EN_COURS) end_game(s, g);
}

static void abort_game(server_t *s, client_t *clientLeave)
{
    game_t *g = game_find_by_id(&s->games, clientLeave->game_id);
    if (!g) return;
    client_t *opponent = (clientLeave == g->joueur1) ? g->joueur2 : g->joueur1;

    char result[MAX_USERNAME + 8];
    char line[MAX_LINE];
    snprintf(result, sizeof result, "ABORT %s", clientLeave->name);
    if (format_over(line, sizeof line, g->game_id,
                    g->game.score_joueurs[0], g->game.score_joueurs[1], result) == 0) {
        send_to_game(s, g, line);        /* the opponent and the spectators (the leaver is dead: skipped) */
    }

    opponent->state = CS_LOGGED_IN;
    opponent->game_id = -1;
    stop_watching(s, g->game_id);
    game_release(g);
}

/* GAMES: the games in progress, "<id>:<player1>:<player2>". */
static void cmd_games(server_t *s, client_t *c, int argc, char **argv)
{
    char   line[MAX_LINE];
    int    count = 0;
    size_t pos;
    (void) argc;
    (void) argv;

    /* a game is listed if the caller plays in it or may watch it (a private game stays invisible) */
    for (int i = 0; i < MAX_GAME; i++) {
        const game_t *g = &s->games.slots[i];
        if (g->in_use && (c->game_id == g->game_id || can_watch(g, c))) count++;
    }
    pos = (size_t) snprintf(line, sizeof line, "OK GAMES %d", count);

    for (int i = 0; i < MAX_GAME; i++) {
        const game_t *g = &s->games.slots[i];
        if (!g->in_use || !(c->game_id == g->game_id || can_watch(g, c))) continue;

        int n = snprintf(line + pos, sizeof line - pos, " %d:%s:%s", g->game_id, g->joueur1->name, g->joueur2->name);
        if (n < 0 || (size_t) n >= sizeof line - pos) { reply_error(c, PERR_MALFORMED); return; }
        pos += (size_t) n;
    }
    send_to(c, line);
}

/* WATCH <game_id>: spectate a game (one at a time: a new WATCH replaces the previous one). */
static void cmd_watch(server_t *s, client_t *c, int argc, char **argv)
{
    (void) argc;

    char *end;
    long  id = strtol(argv[0], &end, 10);
    if (*end != '\0') { reply_error(c, PERR_MALFORMED); return; }

    game_t *g = (id > 0 && id < 1000000) ? game_find_by_id(&s->games, (int) id) : NULL;
    if (g == NULL || !can_watch(g, c)) { reply_error(c, PERR_NO_SUCH_GAME); return; }   /* a private game does not exist for strangers */

    c->watching = g->game_id;

    char line[MAX_LINE];
    snprintf(line, sizeof line, "OK WATCH %d", g->game_id);
    send_to(c, line);
    if (board_line(g, line, sizeof line) == 0) send_to(c, line);
}

static void cmd_unwatch(server_t *s, client_t *c, int argc, char **argv)
{
    (void) s;
    (void) argc;
    (void) argv;

    if (c->watching == -1) { reply_error(c, PERR_NOT_WATCHING); return; }
    c->watching = -1;
    send_to(c, "OK UNWATCH");
}

/* PRIVATE [ON|OFF]: only my friends may watch my games while it is ON. */
static void cmd_private(server_t *s, client_t *c, int argc, char **argv)
{
    char line[MAX_LINE];

    if (argc == 1) {
        if (strcasecmp(argv[0], "ON") == 0)       c->is_private = 1;
        else if (strcasecmp(argv[0], "OFF") == 0) c->is_private = 0;
        else { reply_error(c, PERR_MALFORMED); return; }
    }
    snprintf(line, sizeof line, "OK PRIVATE %s", c->is_private ? "ON" : "OFF");
    send_to(c, line);

    if (c->state == CS_IN_GAME) {
        game_t *g = game_find_by_id(&s->games, c->game_id);
        if (g != NULL) kick_spectators(s, g);
    }
}

/* FRIEND ADD <name> | FRIEND DEL <name> | FRIEND LIST. The people in the list may watch my games
 * even in private mode. One-way: it says nothing about what THEY allow. */
static void cmd_friend(server_t *s, client_t *c, int argc, char **argv)
{
    char line[MAX_LINE];

    if (strcasecmp(argv[0], "LIST") == 0) {
        if (argc != 1) { reply_error(c, PERR_MALFORMED); return; }
    } else if (strcasecmp(argv[0], "ADD") == 0 || strcasecmp(argv[0], "DEL") == 0) {
        if (argc != 2 || strchr(argv[1], ' ') != NULL) { reply_error(c, PERR_MALFORMED); return; }
        if (strcasecmp(argv[0], "ADD") == 0) {
            const client_t *friend = clients_find_by_name(&s->clients, argv[1]);
            if (friend == NULL)  { reply_error(c, PERR_NO_SUCH_USER); return; }
            if (friend == c)     { reply_error(c, PERR_INVALID_ARGUMENT); return; }     /* not yourself */
            if (client_add_friend(c, friend->name) != 0) { reply_error(c, PERR_FRIENDS_FULL); return; }
        } else {
            client_remove_friend(c, argv[1]);
            if (c->state == CS_IN_GAME) {                       /* he may be watching my game right now */
                game_t *g = game_find_by_id(&s->games, c->game_id);
                if (g != NULL) kick_spectators(s, g);
            }
        }
    } else {
        reply_error(c, PERR_MALFORMED);
        return;
    }

    if (strcasecmp(argv[0], "LIST") != 0) {                    /* ADD, DEL: just the new size */
        snprintf(line, sizeof line, "OK FRIEND %d", c->friend_count);
    } else if (format_friends(line, sizeof line, c->friend_count, c->friends) != 0) {
        reply_error(c, PERR_MALFORMED);                         /* cannot happen: see test_protocol */
        return;
    }
    send_to(c, line);
}

/* RANK: the best players, "<name>:<rating>:<wins>:<losses>:<draws>". */
static void cmd_rank(server_t *s, client_t *c, int argc, char **argv)
{
    const rating_t *top[10];
    char            line[MAX_LINE];
    (void) argc;
    (void) argv;

    int    n   = ratings_top(&s->ratings, 10, top);
    size_t pos = (size_t) snprintf(line, sizeof line, "OK RANK %d", n);

    for (int i = 0; i < n; i++) {
        int len = snprintf(line + pos, sizeof line - pos, " %s:%d:%d:%d:%d",
                           top[i]->name, top[i]->rating, top[i]->wins, top[i]->losses, top[i]->draws);
        if (len < 0 || (size_t) len >= sizeof line - pos) { reply_error(c, PERR_MALFORMED); return; }
        pos += (size_t) len;
    }
    send_to(c, line);
}

/* RATING <name>: the rating of a player. A connected player who never played has the starting one. */
static void cmd_rating(server_t *s, client_t *c, int argc, char **argv)
{
    char            line[MAX_LINE];
    const rating_t *r = ratings_find(&s->ratings, argv[0]);
    (void) argc;

    if (r != NULL) {
        snprintf(line, sizeof line, "OK RATING %s %d %d %d %d", r->name, r->rating, r->wins, r->losses, r->draws);
    } else if (clients_find_by_name(&s->clients, argv[0]) != NULL) {
        snprintf(line, sizeof line, "OK RATING %s %d 0 0 0", argv[0], ELO_START);
    } else {
        reply_error(c, PERR_NO_SUCH_USER);
        return;
    }
    send_to(c, line);
}

/* To add a command: write its cmd_xxx() above and add ONE row here. */
static const command_def_t commands[] = {
    /* verb     allowed states                                   min max free  handler   */
    { "LOGIN",     IN_STATE(CS_CONNECTED),                            1,  1,  0,   cmd_login },
    { "LIST",      IN_STATE(CS_LOGGED_IN) | IN_STATE(CS_IN_GAME),     0,  0,  0,   cmd_list  },
    { "WHO",       IN_STATE(CS_LOGGED_IN) | IN_STATE(CS_IN_GAME),     0,  0,  0,   cmd_who   },
    { "QUIT",      IN_STATE(CS_CONNECTED) | IN_STATE(CS_LOGGED_IN) | IN_STATE(CS_IN_GAME),   0,  0,  0,   cmd_quit  },
    { "MSG",       IN_STATE(CS_LOGGED_IN) | IN_STATE(CS_IN_GAME),     1,  2,  1,   cmd_msg   },
    { "GAMES",     IN_STATE(CS_LOGGED_IN) | IN_STATE(CS_IN_GAME),     0,  0,  0,   cmd_games  },
    { "WATCH",     IN_STATE(CS_LOGGED_IN),                            1,  1,  0,   cmd_watch  },
    { "UNWATCH",   IN_STATE(CS_LOGGED_IN),                            0,  0,  0,   cmd_unwatch },
    { "BIO",       IN_STATE(CS_LOGGED_IN) | IN_STATE(CS_IN_GAME),     1,  2,  1,   cmd_bio    },
    { "PRIVATE",   IN_STATE(CS_LOGGED_IN) | IN_STATE(CS_IN_GAME),     0,  1,  0,   cmd_private },
    { "FRIEND",    IN_STATE(CS_LOGGED_IN) | IN_STATE(CS_IN_GAME),     1,  2,  1,   cmd_friend  },
    { "RANK",      IN_STATE(CS_LOGGED_IN) | IN_STATE(CS_IN_GAME),     0,  0,  0,   cmd_rank   },
    { "RATING",    IN_STATE(CS_LOGGED_IN) | IN_STATE(CS_IN_GAME),     1,  1,  0,   cmd_rating },
    { "CHALLENGE", IN_STATE(CS_LOGGED_IN),                            1,  1,  0,   cmd_challenge  },
    { "ACCEPT", IN_STATE(CS_LOGGED_IN),                            0,  0,  0,   cmd_accept  },
    { "REFUSE", IN_STATE(CS_LOGGED_IN),                            0,  0,  0,   cmd_refuse  },
    { "MOVE",      IN_STATE(CS_IN_GAME),                              1,  1,  0,   cmd_move    },
};

static const command_def_t *find_command(const char *verb)
{
    for (size_t i = 0; i < sizeof commands / sizeof commands[0]; i++) {
        if (strcasecmp(verb, commands[i].verb) == 0) return &commands[i];     /* verbs: case-insensitive */
    }
    return NULL;
}

/* One complete line received from `c`. The checks come in this order (PROTOCOL.md):
 * known verb? -> allowed in the client's state? -> right number of arguments? -> run it. */
static void handle_line(server_t *s, client_t *c, char *line)
{
    char *verb, *rest, *argv[MAX_ARGS];

    split_verb(line, &verb, &rest);
    if (*verb == '\0') return;                              /* only blanks: ignored like an empty line */

    const command_def_t *def = find_command(verb);
    if (def == NULL) { reply_error(c, PERR_MALFORMED); return; }

    if (!(def->states & IN_STATE(c->state))) { reply_error(c, PERR_WRONG_STATE); return; }

    int argc = split_args(rest, def->max_args, def->free_text, argv);
    if (argc < 0 || argc < def->min_args) { reply_error(c, PERR_MALFORMED); return; }

    def->handler(s, c, argc, argv);
}

/* ----------------------------------------------------------------- loop ----- */

static void accept_client(server_t *s)
{
    struct sockaddr_in peer;
    socklen_t          peer_len = sizeof peer;       /* in/out parameter: reset at every call */
    char               ip[INET_ADDRSTRLEN];

    int fd = accept(s->listen_fd, (struct sockaddr *) &peer, &peer_len);
    if (fd < 0) {
        if (errno != EINTR && errno != ECONNABORTED) perror("accept");
        return;
    }
    inet_ntop(AF_INET, &peer.sin_addr, ip, sizeof ip);

    if (fd >= FD_SETSIZE) {                          /* select() cannot watch such a number */
        close(fd);
        return;
    }

    client_t *c = clients_add(&s->clients, fd);
    if (c == NULL) {
        char line[MAX_LINE];
        format_error(line, sizeof line, PERR_SERVER_FULL);
        send_line(fd, line);
        close(fd);
        log_msg("connection from %s refused: server full", ip);
        return;
    }
    log_msg("fd %d connected from %s:%d", fd, ip, ntohs(peer.sin_port));
}

/* Removes every client marked dead. Removing a logged-in client broadcasts EVT LEFT,
 * and that broadcast may mark OTHER clients dead: hence the "again" loop. */
static void sweep_dead(server_t *s)
{
    int again;

    do {
        again = 0;
        for (int i = 0; i < MAX_CLIENTS; i++) {
            client_t *c = &s->clients.slots[i];
            if (c->state == CS_FREE || !c->dead) continue;

            int  was_logged_in = (c->state == CS_LOGGED_IN || c->state == CS_IN_GAME);
            char name[MAX_USERNAME + 1];
            snprintf(name, sizeof name, "%s", c->name);

            log_msg("fd %d disconnected%s%s", c->fd, was_logged_in ? " : " : "", was_logged_in ? name : "");
            clear_challenges(s,c);
            if (c->state == CS_IN_GAME)  abort_game(s, c);
            client_release(c);                       /* closes the socket, frees the slot */

            if (was_logged_in) {
                char line[MAX_LINE];
                snprintf(line, sizeof line, "EVT LEFT %s", name);
                broadcast_except(s, NULL, line);     /* may mark other clients dead */
                again = 1;
            }
        }
    } while (again);
}

static void serve_readable_client(server_t *s, client_t *c)
{
    char          line[MAX_LINE];
    line_status_t status;

    int n = net_read(c->fd, &c->in);                 /* ONE read */
    if (n <= 0) {                                    /* 0 = closed by the peer, -1 = error */
        c->dead = 1;
        return;
    }

    /* One read can deliver several lines: extract them ALL, otherwise the
     * remaining ones would stay stuck until the client sends something again. */
    while (!c->dead && (status = line_buf_next(&c->in, line)) != LINE_NONE) {
        if (status == LINE_TOO_LONG) reply_error(c, PERR_LINE_TOO_LONG);    /* no disconnection */
        else handle_line(s, c, line);
    }
}

static void run(server_t *s)
{
    while (running) {
        fd_set readable;
        int    max_fd = s->listen_fd;

        /* select() MODIFIES the set: it must be rebuilt at every turn */
        FD_ZERO(&readable);
        FD_SET(s->listen_fd, &readable);
        for (int i = 0; i < MAX_CLIENTS; i++) {
            const client_t *c = &s->clients.slots[i];
            if (c->state == CS_FREE) continue;
            FD_SET(c->fd, &readable);
            if (c->fd > max_fd) max_fd = c->fd;
        }

        if (select(max_fd + 1, &readable, NULL, NULL, NULL) < 0) {
            if (errno == EINTR) continue;            /* a signal (CTRL-C): the loop tests `running` */
            perror("select");
            break;
        }

        if (FD_ISSET(s->listen_fd, &readable)) accept_client(s);

        for (int i = 0; i < MAX_CLIENTS; i++) {
            client_t *c = &s->clients.slots[i];
            if (c->state == CS_FREE || c->dead) continue;
            if (FD_ISSET(c->fd, &readable)) serve_readable_client(s, c);
        }

        sweep_dead(s);
    }
}

int main(int argc, char **argv)
{
    int                port = DEFAULT_PORT;
    server_t           server;
    struct sigaction   sa;
    

    if (argc > 3) {
        fprintf(stderr, "usage: %s [port [save_dir]]\n", argv[0]);
        return 1;
    }
    if (argc >= 2) port = atoi(argv[1]);             /* create_server_socket() checks the range */

    signal(SIGPIPE, SIG_IGN);                        /* a client leaving must not kill the server */

    memset(&sa, 0, sizeof sa);                       /* no SA_RESTART: select() returns EINTR */
    sa.sa_handler = on_stop_signal;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    games_init(&server.games);
    server.save_dir = (argc == 3) ? argv[2] : "saves";
    snprintf(server.ratings_path, sizeof server.ratings_path, "%s/ratings.txt", server.save_dir);
    if (ratings_load(&server.ratings, server.ratings_path) < 0) {        /* never overwrite a file we cannot read */
        fprintf(stderr, "cannot start: fix or remove %s\n", server.ratings_path);
        return 1;
    }
    srand(time(NULL));
    clients_init(&server.clients);
    server.listen_fd = create_server_socket(port);
    if (server.listen_fd < 0) return 1;
    log_msg("listening on port %d (max %d clients), games saved in %s/, %d rated players", port, MAX_CLIENTS, server.save_dir, server.ratings.count);

    run(&server);

    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (server.clients.slots[i].state != CS_FREE) client_release(&server.clients.slots[i]);
    }
    close(server.listen_fd);
    log_msg("stopped");
    return 0;
}