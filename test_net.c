/* test_net.c - tests of net.c. Most of them need NO network: the line buffer is pure.
 *   make test    (or: gcc -o test_net test_net.c net.c && ./test_net)
 */

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include "net.h"

static int checks = 0;
static int failures = 0;

static void check(const char *name, int condition)
{
    checks++;
    if (!condition) {
        failures++;
        printf("  FAIL: %s\n", name);
    }
}

/* lines and events collected while feeding the buffer */
typedef struct {
    char lines[16][MAX_LINE];
    int  count;
    int  too_long;
} collected_t;

/* Feeds `data` the way the server does: append what fits, then drain ALL the lines. */
static void feed(line_buf_t *lb, const char *data, size_t n, collected_t *out)
{
    size_t off = 0;

    while (off < n) {
        size_t stored = line_buf_append(lb, data + off, n - off);
        char   line[MAX_LINE];
        line_status_t status;

        off += stored;
        while ((status = line_buf_next(lb, line)) != LINE_NONE) {
            if (status == LINE_TOO_LONG) out->too_long++;
            else if (out->count < 16) strcpy(out->lines[out->count++], line);
        }
        if (stored == 0) break;
    }
}

static void test_framing(void)
{
    printf("line buffer (no network)\n");
    line_buf_t  lb;
    collected_t got;

    line_buf_init(&lb);
    memset(&got, 0, sizeof got);
    feed(&lb, "AB", 2, &got);
    check("'AB' alone: no line yet", got.count == 0);
    feed(&lb, "C\nD", 3, &got);
    check("'ABC' is complete", got.count == 1 && strcmp(got.lines[0], "ABC") == 0);
    feed(&lb, "E\n", 2, &got);
    check("'DE' is complete (a line cut in 3 pieces)", got.count == 2 && strcmp(got.lines[1], "DE") == 0);

    line_buf_init(&lb);
    memset(&got, 0, sizeof got);
    feed(&lb, "LOGIN a\nLIST\nQUIT\n", 18, &got);
    check("3 lines in one chunk are ALL extracted",
          got.count == 3 && strcmp(got.lines[0], "LOGIN a") == 0
          && strcmp(got.lines[1], "LIST") == 0 && strcmp(got.lines[2], "QUIT") == 0);

    line_buf_init(&lb);
    memset(&got, 0, sizeof got);
    feed(&lb, "HI\r\n\r\n\nBYE\n", 12, &got);
    check("CRLF stripped, empty lines skipped", got.count == 2 && strcmp(got.lines[0], "HI") == 0
          && strcmp(got.lines[1], "BYE") == 0);

    {   /* byte by byte gives the same lines */
        const char *msg = "MOVE 3\nMSG bob hi there\n";
        line_buf_init(&lb);
        memset(&got, 0, sizeof got);
        for (size_t i = 0; msg[i] != '\0'; i++) feed(&lb, msg + i, 1, &got);
        check("byte by byte: same 2 lines", got.count == 2 && strcmp(got.lines[0], "MOVE 3") == 0
              && strcmp(got.lines[1], "MSG bob hi there") == 0);
    }

    {   /* limits: 511 chars + '\n' = 512 bytes is allowed, 512 chars is not */
        char big[700];

        memset(big, 'x', 511);
        big[511] = '\n';
        line_buf_init(&lb);
        memset(&got, 0, sizeof got);
        feed(&lb, big, 512, &got);
        check("511 characters + newline accepted", got.count == 1 && strlen(got.lines[0]) == 511 && got.too_long == 0);

        memset(big, 'x', 600);
        memcpy(big + 600, "\nOK\n", 4);
        line_buf_init(&lb);
        memset(&got, 0, sizeof got);
        feed(&lb, big, 604, &got);
        check("600 characters: exactly ONE LINE_TOO_LONG", got.too_long == 1);
        check("the line after the too-long one arrives intact", got.count == 1 && strcmp(got.lines[0], "OK") == 0);
        check("buffer is never left full after draining", lb.len < MAX_LINE);
    }
}

static void test_net_read_and_send_line(void)
{
    printf("net_read / send_line on a socket pair\n");
    int         sv[2];
    line_buf_t  lb;
    char        line[MAX_LINE];
    char        buffer[1024];

    signal(SIGPIPE, SIG_IGN);
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) < 0) { perror("socketpair"); exit(1); }
    line_buf_init(&lb);

    check("write 'AB' (no newline): net_read returns 2", write(sv[0], "AB", 2) == 2 && net_read(sv[1], &lb) == 2);
    check("... no line yet", line_buf_next(&lb, line) == LINE_NONE);
    write(sv[0], "C\nD", 3);
    check("net_read returns 3", net_read(sv[1], &lb) == 3);
    check("... 'ABC' is complete", line_buf_next(&lb, line) == LINE_OK && strcmp(line, "ABC") == 0);

    check("send_line HELLO returns 0", send_line(sv[0], "HELLO") == 0);
    ssize_t n = read(sv[1], buffer, sizeof buffer);
    check("the peer receives exactly 48 45 4c 4c 4f 0a", n == 6 && memcmp(buffer, "HELLO\n", 6) == 0);

    {
        char msg[600];
        memset(msg, 'x', 511);
        msg[511] = '\0';
        check("send_line: 511 characters accepted", send_line(sv[0], msg) == 0);
        n = read(sv[1], buffer, sizeof buffer);
        check("... 512 bytes sent, the last one is the newline", n == 512 && buffer[511] == '\n');
        memset(msg, 'x', 512);
        msg[512] = '\0';
        check("send_line: 512 characters refused", send_line(sv[0], msg) == -1);
    }
    check("send_line: a message containing a newline is refused", send_line(sv[0], "A\nB") == -1);
    send_line(sv[0], "MARK");
    n = read(sv[1], buffer, sizeof buffer);
    check("... and the refused messages sent NOTHING", n == 5 && memcmp(buffer, "MARK\n", 5) == 0);

    close(sv[0]);
    check("net_read returns 0 when the peer closed", net_read(sv[1], &lb) == 0);
    close(sv[1]);

    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) < 0) exit(1);
    close(sv[1]);
    {
        int r1 = send_line(sv[0], "to a closed peer");
        int r2 = send_line(sv[0], "again");
        check("send_line to a closed peer: -1, no crash (SIGPIPE ignored)", r1 == -1 || r2 == -1);
    }
    close(sv[0]);
}

static void test_real_sockets(void)
{
    printf("create_server_socket / connect_to_server (real TCP on localhost)\n");
    int         port = 20000 + (int) (getpid() % 20000);
    int         listen_fd = create_server_socket(port);
    char        buffer[64];

    check("create_server_socket works", listen_fd >= 0);
    if (listen_fd < 0) return;

    int client_fd = connect_to_server("127.0.0.1", port);
    check("connect_to_server works", client_fd >= 0);

    int server_side = accept(listen_fd, NULL, NULL);
    check("accept returns a NEW descriptor", server_side >= 0 && server_side != listen_fd);
    check("send_line over TCP", send_line(client_fd, "PING") == 0);
    ssize_t n = read(server_side, buffer, sizeof buffer);
    check("received 'PING\\n'", n == 5 && memcmp(buffer, "PING\n", 5) == 0);

    check("second server on the same port is refused", create_server_socket(port) == -1);
    check("invalid ports refused", create_server_socket(0) == -1 && create_server_socket(70000) == -1);
    check("invalid IPv4 address refused", connect_to_server("not.an.ip", port) == -1);

    close(server_side);
    close(client_fd);
    close(listen_fd);
    check("connection refused when nobody listens", connect_to_server("127.0.0.1", port) == -1);
}

int main(void)
{
    test_framing();
    test_net_read_and_send_line();
    test_real_sockets();
    printf("\n%d checks, %d failed: %s\n", checks, failures, failures ? "SOME TESTS FAIL" : "ALL TESTS PASS");
    return failures ? 1 : 0;
}