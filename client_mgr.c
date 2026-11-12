#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "client_mgr.h"

void clients_init(client_table_t *t)
{
    memset(t, 0, sizeof *t);
    for (int i = 0; i < MAX_CLIENTS; i++) {
        t->slots[i].fd = -1;
        t->slots[i].state = CS_FREE;
    }
}

client_t *clients_add(client_table_t *t, int fd)
{
    for (int i = 0; i < MAX_CLIENTS; i++) {
        client_t *c = &t->slots[i];
        if (c->state == CS_FREE) {
            c->fd = fd;
            c->state = CS_CONNECTED;
            c->dead = 0;
            c->name[0] = '\0';
            line_buf_init(&c->in);
            c->challenged_by = -1;
            c->game_id = -1;
            c->challenge_target = -1;
            c->watching = -1;
            c->bio_count = 0;
            c->is_private = 0;
            c->friend_count = 0;
            
            return c;
        }
    }
    return NULL;
}

client_t *clients_find_by_name(client_table_t *t, const char *name)
{
    for (int i = 0; i < MAX_CLIENTS; i++) {
        client_t *c = &t->slots[i];
        if ((c->state == CS_LOGGED_IN || c->state == CS_IN_GAME) && strcmp(c->name, name) == 0) return c;
    }
    return NULL;
}

int clients_count_logged_in(const client_table_t *t)
{
    int count = 0;

    for (int i = 0; i < MAX_CLIENTS; i++) {
        if ((t->slots[i].state == CS_LOGGED_IN || t->slots[i].state == CS_IN_GAME) && !t->slots[i].dead) count++;
    }
    return count;
}

void client_release(client_t *c)
{
    if (c->fd >= 0) close(c->fd);
    c->fd = -1;
    c->state = CS_FREE;
    c->dead = 0;
    c->name[0] = '\0';
    line_buf_init(&c->in);
}

int client_has_friend(const client_t *c, const char *name)
{
    for (int i = 0; i < c->friend_count; i++) {
        if (strcmp(c->friends[i], name) == 0) return 1;
    }
    return 0;
}

int client_add_friend(client_t *c, const char *name)
{
    if (client_has_friend(c, name)) return 0;
    if (c->friend_count >= MAX_FRIENDS) return -1;
    snprintf(c->friends[c->friend_count], sizeof c->friends[0], "%s", name);
    c->friend_count++;
    return 0;
}

void client_remove_friend(client_t *c, const char *name)
{
    for (int i = 0; i < c->friend_count; i++) {
        if (strcmp(c->friends[i], name) != 0) continue;
        for (int j = i; j + 1 < c->friend_count; j++) {                  /* shift the others down */
            memcpy(c->friends[j], c->friends[j + 1], sizeof c->friends[0]);
        }
        c->friend_count--;
        return;
    }
}
