#ifndef NET_H
#define NET_H

#include <stddef.h>

/* Sockets and line cutting, shared by the server and the client.
 * Nothing about the game or the commands here (no LOGIN, no MOVE). */

#define MAX_LINE 512            /* max line size from protocol.md, '\n' included */


/* sockets */

/* Listening TCP socket on `port` (all interfaces): socket, SO_REUSEADDR, bind, listen.
 * Returns the fd, or -1 on error (perror called, nothing left open). */
int create_server_socket(int port);

/* TCP socket connected to `ip` (like "127.0.0.1") on `port`.
 * Returns the fd, or -1 on error (perror called, nothing left open). */
int connect_to_server(const char *ip, int port);

/* Sends `msg` plus a '\n'. `msg` must not contain a '\n'.
 * Loops until everything is written (write() can write less).
 * Returns 0, or -1 on error or if the line is longer than MAX_LINE. */
int send_line(int fd, const char *msg);


/* line buffer */

/* One per connection: bytes received but not yet returned as lines.
 * Defined here so net.c needs nothing else. */
typedef struct {
    char   data[MAX_LINE];      /* bytes received, not yet returned */
    size_t len;                 /* bytes in data */
    int    discarding;          /* 1 while skipping the end of a too long line */
} line_buf_t;

typedef enum {
    LINE_NONE = 0,              /* no complete line yet */
    LINE_OK,                    /* a line was copied into `out` */
    LINE_TOO_LONG               /* line longer than MAX_LINE: reply ERR 401, skip the rest, no disconnection */
} line_status_t;

/* Empties the buffer. Call it once when a connection is created. */
void line_buf_init(line_buf_t *lb);

/* Adds up to `n` bytes. Doesn't touch any socket (so it can be tested alone).
 * Returns how many bytes were stored: at most the free space. */
size_t line_buf_append(line_buf_t *lb, const char *data, size_t n);

/* Takes the next complete line out of the buffer, if any.
 * - `out` needs room for MAX_LINE bytes.
 * - the line is copied without its '\n' (and '\r'), NUL-terminated.
 * - empty lines are skipped (protocol.md: ignored, no reply).
 * - a full buffer with no '\n' is a too long line: LINE_TOO_LONG once, then
 *   bytes are dropped up to the next '\n'.
 * One read can bring several lines: call this in a loop until LINE_NONE,
 * or the remaining lines stay stuck. After LINE_NONE the buffer is never full. */
line_status_t line_buf_next(line_buf_t *lb, char *out);

/* One read() on `fd`, appended to `lb`.
 * Call it only when select() says `fd` is readable, and after the previous
 * line_buf_next() loop returned LINE_NONE.
 * Returns > 0: bytes read and stored, 0: the peer closed, -1: error (perror called). */
int net_read(int fd, line_buf_t *lb);

#endif