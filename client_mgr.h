#ifndef CLIENT_MGR_H
#define CLIENT_MGR_H

#include "net.h"
#include "protocol.h"

/* Table of connected clients: a fixed array, no malloc.
 * 20 so that the reply to LIST fits in one line (checked at compile time in server.c). */
#define MAX_CLIENTS 20

typedef enum {
    CS_FREE = 0,            /* unused slot */
    CS_CONNECTED,           /* socket open, no username yet */
    CS_LOGGED_IN,            /* in the lobby */
    CS_IN_GAME
} client_state_t;

typedef struct {
    int            fd;                      /* socket, -1 if the slot is free */
    client_state_t state;
    int            dead;                    /* marked for removal, cleaned up after the loop */
    char           name[MAX_USERNAME + 1];
    line_buf_t     in;                      /* received bytes, not yet cut into lines */
    int            challenged_by;           /* slot of whoever challenged me, -1 if none */
    int            game_id;                 /* id of my current game, -1 if none */
    char           bio[MAX_BIO_LINES][MAX_BIO_LINE + 1];   /* my bio, lost when I leave */
    int            bio_count;
    int            is_private;              /* 1: only my friends can watch my games */
    char           friends[MAX_FRIENDS][MAX_USERNAME + 1];   /* my friends, lost when I leave */
    int            friend_count;
    int            watching;                /* id of the game I watch, -1 if none */
    int            challenge_target;        /* slot of whoever I challenged, -1 if none */
    
} client_t;

typedef struct {
    client_t slots[MAX_CLIENTS];
} client_table_t;

void clients_init(client_table_t *t);

/* Takes a free slot for the new connection `fd` (state CS_CONNECTED).
 * Returns NULL if the table is full (the caller closes fd). */
client_t *clients_add(client_table_t *t, int fd);

/* Logged-in client with this exact name, or NULL. */
client_t *clients_find_by_name(client_table_t *t, const char *name);

/* Number of logged-in clients not marked dead. */
int clients_count_logged_in(const client_table_t *t);

/* Friend list of `c` (at most MAX_FRIENDS names). */
int  client_has_friend(const client_t *c, const char *name);                /* 1 if `name` is a friend */
int  client_add_friend(client_t *c, const char *name);                      /* 0 if added (or already there), -1 if the list is full */
void client_remove_friend(client_t *c, const char *name);                   /* does nothing if he is not there */

/* The only place where a client really goes away: closes the socket, frees the slot. */
void client_release(client_t *c);

#endif
