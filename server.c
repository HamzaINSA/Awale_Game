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
#include "client_mgr.h"
#include "net.h"
#include "protocol.h"

#define DEFAULT_PORT 9999

/* The reply to LIST must fit in ONE line. Worst case:
 * "OK LIST " + count + MAX_CLIENTS * (" " + name + ":" + "FREE").
 * If you raise MAX_CLIENTS or MAX_USERNAME too much, this line stops compiling. */
typedef char list_fits_in_one_line[(8 + 3 + MAX_CLIENTS * (1 + MAX_USERNAME + 1 + 4) < MAX_LINE) ? 1 : -1];

typedef struct {
    client_table_t clients;
    int            listen_fd;
} server_t;

static volatile sig_atomic_t running = 1;       /* set to 0 by CTRL-C */

static void on_stop_signal(int sig)
{
    (void) sig;
    running = 0;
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
        if (c->state == CS_LOGGED_IN && !c->dead && c != except) send_to(c, line);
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
        if (other->state != CS_LOGGED_IN || other->dead) continue;

        /* FREE for now: BUSY (in a game) will come with the games */
        int n = snprintf(line + pos, sizeof line - pos, " %s:%s", other->name, "FREE");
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

    snprintf(line, sizeof line, "OK WHO %s LOGGED_IN", c->name);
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

/* To add a command: write its cmd_xxx() above and add ONE row here. */
static const command_def_t commands[] = {
    /* verb     allowed states                                   min max free  handler   */
    { "LOGIN", IN_STATE(CS_CONNECTED),                            1,  1,  0,   cmd_login },
    { "LIST",  IN_STATE(CS_LOGGED_IN),                            0,  0,  0,   cmd_list  },
    { "WHO",   IN_STATE(CS_LOGGED_IN),                            0,  0,  0,   cmd_who   },
    { "QUIT",  IN_STATE(CS_CONNECTED) | IN_STATE(CS_LOGGED_IN),   0,  0,  0,   cmd_quit  },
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

            int  was_logged_in = (c->state == CS_LOGGED_IN);
            char name[MAX_USERNAME + 1];
            snprintf(name, sizeof name, "%s", c->name);

            log_msg("fd %d disconnected%s%s", c->fd, was_logged_in ? " : " : "", was_logged_in ? name : "");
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

    if (argc > 2) {
        fprintf(stderr, "usage: %s [port]\n", argv[0]);
        return 1;
    }
    if (argc == 2) port = atoi(argv[1]);             /* create_server_socket() checks the range */

    signal(SIGPIPE, SIG_IGN);                        /* a client leaving must not kill the server */

    memset(&sa, 0, sizeof sa);                       /* no SA_RESTART: select() returns EINTR */
    sa.sa_handler = on_stop_signal;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    clients_init(&server.clients);
    server.listen_fd = create_server_socket(port);
    if (server.listen_fd < 0) return 1;
    log_msg("listening on port %d (max %d clients)", port, MAX_CLIENTS);

    run(&server);

    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (server.clients.slots[i].state != CS_FREE) client_release(&server.clients.slots[i]);
    }
    close(server.listen_fd);
    log_msg("stopped");
    return 0;
}