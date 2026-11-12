#ifndef CLIENT_MGR_H
#define CLIENT_MGR_H

#include "net.h"
#include "protocol.h"

/* Table of connected clients: a FIXED array, no malloc (see the architecture decisions).
 * 20 because the reply to LIST must fit in one line of MAX_LINE bytes (checked at
 * compile time in server.c). */
#define MAX_CLIENTS 20

typedef enum {
    CS_FREE = 0,            /* unused slot                                  */
    CS_CONNECTED,           /* socket open, no username yet                 */
    CS_LOGGED_IN,            /* in the lobby                                 */
    CS_IN_GAME
} client_state_t;

typedef struct {
    int            fd;                      /* socket, -1 when the slot is free          */
    client_state_t state;
    int            dead;                    /* marked for removal, swept after the loop  */
    char           name[MAX_USERNAME + 1];
    line_buf_t     in;                      /* bytes received, not yet cut into lines   */
    int            challenged_by;           /* id of the player who is looking to challenge you, -1 else */
    int            game_id;                 /* to get the game in which the player is involved, -1 else */
    char           bio[MAX_BIO_LINES][MAX_BIO_LINE + 1];   /* the user's bio, lost when he leaves */
    int            bio_count;
    int            is_private;              /* 1: only my friends may watch my games */
    char           friends[MAX_FRIENDS][MAX_USERNAME + 1];   /* who may watch them (lost when I leave) */
    int            friend_count;
    int            watching;                /* id of the game this client spectates, -1 else */
    int            challenge_target;        /* id of the player who we re trying to challenge, -1 else */
    
} client_t;

typedef struct {
    client_t slots[MAX_CLIENTS];
} client_table_t;

void clients_init(client_table_t *t);

/* Takes a free slot for the new connection `fd` (state CS_CONNECTED).
 * Returns NULL if the table is full (the caller closes fd). */
client_t *clients_add(client_table_t *t, int fd);

/* Logged-in client with this exact username, or NULL. */
client_t *clients_find_by_name(client_table_t *t, const char *name);

/* Number of logged-in clients that are not marked dead. */
int clients_count_logged_in(const client_table_t *t);

/* Friend list of `c` (names, at most MAX_FRIENDS). */
int  client_has_friend(const client_t *c, const char *name);                /* 1 if `name` is a friend */
int  client_add_friend(client_t *c, const char *name);                      /* 0 ok (also if already there), -1 if full */
void client_remove_friend(client_t *c, const char *name);                   /* does nothing if not there */

/* THE ONE place where a client disappears: closes its socket and frees the slot. */
void client_release(client_t *c);

#endif
