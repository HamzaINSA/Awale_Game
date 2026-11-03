#ifndef NET_H
#define NET_H

#include <stddef.h>

/* Network plumbing shared by the server and the client.
 *
 * This module knows NOTHING about the game or about the protocol commands
 * (no LOGIN, no MOVE): it only
 *   - creates / connects sockets,
 *   - sends one line,
 *   - cuts the incoming byte stream into lines (TCP has no message boundaries).
 * What a line MEANS is decided elsewhere (protocol.c, server.c, client.c).
 */

#define MAX_LINE 512            /* PROTOCOL.md: a line is at most 512 bytes, '\n' included */


/* ------------------------------------------------------------ sockets --- */

/* Creates a TCP socket listening on `port` (all interfaces):
 * socket, SO_REUSEADDR, bind, listen.
 * Returns the listening descriptor, or -1 on error (perror already called,
 * and nothing is left open). */
int create_server_socket(int port);

/* Creates a TCP socket connected to `ip` (dotted notation, e.g. "127.0.0.1") : `port`.
 * Returns the connected descriptor, or -1 on error (perror already called,
 * and nothing is left open). */
int connect_to_server(const char *ip, int port);

/* Sends `msg` followed by '\n'. `msg` must NOT contain '\n' itself.
 * Writes EVERYTHING (write() may write less than asked, so it loops).
 * Returns 0 on success, -1 on error or if the line would be longer than
 * MAX_LINE (the protocol forbids such lines). */
int send_line(int fd, const char *msg);


/* ---------------------------------------------------------- line buffer --- */

/* One per connection: the bytes received but not yet returned as lines.
 * Lives here (and not in a client table) so that net.c depends on nothing else. */
typedef struct {
    char   data[MAX_LINE];      /* bytes received, not yet returned as a line */
    size_t len;                 /* number of valid bytes in data              */
    int    discarding;          /* 1 while skipping the end of a too-long line */
} line_buf_t;

typedef enum {
    LINE_NONE = 0,              /* no complete line available yet                       */
    LINE_OK,                    /* one line was copied into `out`                       */
    LINE_TOO_LONG               /* a line exceeded MAX_LINE: the caller replies ERR 401;
                                 * the rest of that line is skipped, NO disconnection   */
} line_status_t;

/* Empties the buffer. Call once when a connection is created. */
void line_buf_init(line_buf_t *lb);

/* Adds up to `n` bytes to the buffer. Does NOT touch any socket (so it can be
 * tested without network). Returns how many bytes were stored: at most the free
 * space, which may be less than `n` when the buffer is nearly full. */
size_t line_buf_append(line_buf_t *lb, const char *data, size_t n);

/* Extracts the next complete line, if any.
 *   - `out` must hold at least MAX_LINE bytes.
 *   - The line is copied WITHOUT its '\n' (and without a trailing '\r'),
 *     NUL-terminated, and removed from the buffer.
 *   - Empty lines are skipped silently (PROTOCOL.md: ignored, no reply).
 *   - A buffer full (MAX_LINE bytes) without any '\n' is a too-long line:
 *     returns LINE_TOO_LONG once, then silently drops bytes up to the next '\n'.
 *
 * ONE read can deliver SEVERAL lines: call this in a loop until it returns
 * LINE_NONE, otherwise the remaining lines stay stuck until the next message.
 * After LINE_NONE, the buffer is never full (there is always room to read). */
line_status_t line_buf_next(line_buf_t *lb, char *out);

/* Performs ONE read() on `fd` and appends what was read to `lb`.
 * Call it only when select() says `fd` is readable, and only after the previous
 * line_buf_next() loop returned LINE_NONE.
 * Returns: > 0  number of bytes read and stored
 *            0  the peer closed the connection (a normal disconnection)
 *           -1  error (perror already called) */
int net_read(int fd, line_buf_t *lb);

#endif