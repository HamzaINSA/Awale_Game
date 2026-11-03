/* net.c - network plumbing shared by the server and the client.
 * Knows nothing about the game or the protocol commands: see net.h. */

#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include "net.h"

int create_server_socket(int port)
{
    if (port < 1 || port > 65535) {
        fprintf(stderr, "create_server_socket: invalid port %d\n", port);
        return -1;
    }

    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        perror("socket");
        return -1;
    }

    int opt = 1;
    if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof opt) < 0) { // allow restarting the server right after it stopped
        perror("setsockopt");
        close(fd);
        return -1;
    }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(port);

    if (bind(fd, (struct sockaddr *) &addr, sizeof addr) < 0) {
        perror("bind");
        close(fd);
        return -1;
    }

    if (listen(fd, 5) < 0) {
        perror("listen");
        close(fd);
        return -1;
    }

    return fd;
}

int connect_to_server(const char *ip, int port)
{
    if (port < 1 || port > 65535) {
        fprintf(stderr, "connect_to_server: invalid port %d\n", port);
        return -1;
    }

    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        perror("socket");
        return -1;
    }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);                  /* no bind(): the OS picks our port */

    if (inet_pton(AF_INET, ip, &addr.sin_addr) != 1) {      /* 1 = success, 0 = bad format */
        fprintf(stderr, "connect_to_server: invalid IPv4 address: %s\n", ip);
        close(fd);
        return -1;
    }

    if (connect(fd, (struct sockaddr *) &addr, sizeof addr) < 0) {
        perror("connect");
        close(fd);
        return -1;
    }

    return fd;
}

int send_line(int fd, const char *msg)
{
    size_t len = strlen(msg);
    if (len + 1 > MAX_LINE || strchr(msg, '\n') != NULL) {
        fprintf(stderr, "send_line: message too long, or containing a newline\n");
        return -1;
    }

    char line[MAX_LINE];
    size_t total = 0;
    memcpy(line, msg, len);
    line[len] = '\n';
    total = len + 1;

    size_t sent = 0;
    while (sent < total) {
        ssize_t n = write(fd, line + sent, total - sent);
        if (n < 0) {
            if (errno == EINTR) continue;
            else { perror("write"); return -1; }
        }
        else sent += n;
    }

    return 0;
}

/* ---------------------------------------------------------- line buffer --- */

void line_buf_init(line_buf_t *lb)
{
    lb->len = 0;
    lb->discarding = 0;
}

size_t line_buf_append(line_buf_t *lb, const char *data, size_t n)
{
    size_t room = MAX_LINE - lb->len;

    if (n > room) n = room;                 /* never write past the end of data[] */
    if (n == 0) return 0;
    memcpy(lb->data + lb->len, data, n);
    lb->len += n;
    return n;
}

line_status_t line_buf_next(line_buf_t *lb, char *out)
{
    for (;;) {
        /* the buffer is NOT a C string: memchr, never strchr */
        char *newline = memchr(lb->data, '\n', lb->len);

        if (lb->discarding) {                       /* skipping the end of a too-long line */
            if (newline == NULL) {
                lb->len = 0;                        /* still no '\n': drop everything */
                return LINE_NONE;
            }
            size_t consumed = (size_t) (newline - lb->data) + 1;
            memmove(lb->data, lb->data + consumed, lb->len - consumed);
            lb->len -= consumed;
            lb->discarding = 0;
            continue;                               /* look for the next line */
        }

        if (newline == NULL) {
            if (lb->len == MAX_LINE) {              /* full and no '\n': line too long */
                lb->len = 0;
                lb->discarding = 1;
                return LINE_TOO_LONG;
            }
            return LINE_NONE;                       /* incomplete line: wait for more bytes */
        }

        size_t consumed = (size_t) (newline - lb->data) + 1;    /* the line + its '\n' */
        size_t n = consumed - 1;                                /* the line without '\n' */

        if (n > 0 && lb->data[n - 1] == '\r') n--;              /* tolerate "\r\n" */
        memcpy(out, lb->data, n);
        out[n] = '\0';                                          /* this '\0' comes from us */

        memmove(lb->data, lb->data + consumed, lb->len - consumed);   /* memmove: overlapping */
        lb->len -= consumed;

        if (n == 0) continue;                       /* empty line: ignored, look at the next one */
        return LINE_OK;
    }
}

int net_read(int fd, line_buf_t *lb)
{
    char tmp[MAX_LINE];
    size_t room = MAX_LINE - lb->len;

    assert(room > 0);        /* guaranteed if the caller drained with line_buf_next() */

    for (;;) {
        ssize_t n = read(fd, tmp, room);
        if (n < 0) {
            if (errno == EINTR) continue;
            perror("read");
            return -1;
        }
        if (n == 0) return 0;                       /* the peer closed: normal disconnection */
        return (int) line_buf_append(lb, tmp, (size_t) n);
    }
}