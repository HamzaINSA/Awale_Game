#!/usr/bin/env python3
"""End-to-end test of the server: real TCP connections, exactly what `nc` does but scripted.

    python3 test_server.py [./server] [port]

Starts the server itself, plays scenarios, stops it, and reports.
"""
import os
import signal
import socket
import subprocess
import sys
import time

SERVER = sys.argv[1] if len(sys.argv) > 1 else "./server"
PORT = int(sys.argv[2]) if len(sys.argv) > 2 else 9777

checks = 0
failures = 0


def check(name, condition):
    global checks, failures
    checks += 1
    if not condition:
        failures += 1
        print("  FAIL:", name)


class Client:
    """A raw TCP client reading complete lines."""

    def __init__(self):
        self.sock = socket.create_connection(("127.0.0.1", PORT), timeout=2)
        self.buf = b""

    def send(self, text):
        self.sock.sendall(text.encode())

    def line(self, timeout=1.0):
        """Next line, None if nothing arrives within `timeout`, '<EOF>' if the server closed."""
        self.sock.settimeout(timeout)
        while b"\n" not in self.buf:
            try:
                data = self.sock.recv(4096)
            except socket.timeout:
                return None
            except ConnectionResetError:
                return "<EOF>"
            if not data:
                return "<EOF>"
            self.buf += data
        text, self.buf = self.buf.split(b"\n", 1)
        return text.decode()

    def cmd(self, text):
        self.send(text + "\n")
        return self.line()

    def silent(self, timeout=0.3):
        return self.line(timeout) is None

    def drain(self):
        """Throws away the pending events (EVT JOIN ...) so that the next line is a reply."""
        while self.line(0.2) is not None:
            pass

    def close(self):
        self.sock.close()

    def abort(self):
        """Closes with a TCP reset (as a crashed client would)."""
        import struct
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("ii", 1, 0))
        self.sock.close()


def login(name):
    c = Client()
    reply = c.cmd("LOGIN " + name)
    check("LOGIN %s -> OK" % name, reply == "OK LOGIN " + name)
    return c


def list_entries(reply):
    parts = reply.split()
    return parts[0:2], int(parts[2]), set(parts[3:])


def main():
    server = subprocess.Popen([SERVER, str(PORT)], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    for _ in range(50):                      # wait until the port accepts connections
        try:
            socket.create_connection(("127.0.0.1", PORT), timeout=0.2).close()
            break
        except OSError:
            time.sleep(0.1)
    time.sleep(0.2)

    print("login and lobby")
    alice = login("alice")
    bob = Client()
    check("bob before LOGIN: LIST refused (403)", bob.cmd("LIST").startswith("ERR 403"))
    check("bob before LOGIN: WHO refused (403)", bob.cmd("WHO").startswith("ERR 403"))
    check("invalid username (space inside is split: 2 args -> 402)", bob.cmd("LOGIN a b").startswith("ERR 402"))
    check("invalid username (slash) -> 102", bob.cmd("LOGIN a/b").startswith("ERR 102"))
    check("username too long (17) -> 102", bob.cmd("LOGIN " + "x" * 17).startswith("ERR 102"))
    check("LOGIN without argument -> 402", bob.cmd("LOGIN").startswith("ERR 402"))
    check("username taken -> 101", bob.cmd("LOGIN alice").startswith("ERR 101"))
    check("bob logs in", bob.cmd("LOGIN bob") == "OK LOGIN bob")
    check("alice receives EVT JOIN bob", alice.line() == "EVT JOIN bob")
    check("bob does NOT receive his own JOIN", bob.silent())
    check("LOGIN twice -> 403", bob.cmd("LOGIN carol").startswith("ERR 403"))

    head, n, names = list_entries(alice.cmd("LIST"))
    check("LIST: 'OK LIST 2 alice:FREE bob:FREE'", head == ["OK", "LIST"] and n == 2 and names == {"alice:FREE", "bob:FREE"})
    check("WHO", alice.cmd("WHO") == "OK WHO alice LOGGED_IN")
    check("verbs are case-insensitive", alice.cmd("who") == "OK WHO alice LOGGED_IN")
    check("unknown verb -> 402", alice.cmd("DANCE").startswith("ERR 402"))
    check("extra argument -> 402", alice.cmd("LIST now").startswith("ERR 402"))
    check("empty line: ignored, no reply", (alice.send("\n"), alice.silent())[1])
    check("blank line: ignored, no reply", (alice.send("   \n"), alice.silent())[1])

    print("framing over a real socket")
    alice.send("LI")
    time.sleep(0.2)
    check("'LI' alone: no reply yet", alice.silent(0.2))
    alice.send("ST\n")
    check("'LI' then 'ST\\n' = LIST", alice.line().startswith("OK LIST 2"))
    alice.send("WHO\nLIST\nWHO\n")
    check("3 commands in one packet: reply 1", alice.line() == "OK WHO alice LOGGED_IN")
    check("3 commands in one packet: reply 2", alice.line().startswith("OK LIST 2"))
    check("3 commands in one packet: reply 3 (not stuck in the buffer)", alice.line() == "OK WHO alice LOGGED_IN")
    alice.send("WHO\r\n")
    check("CRLF accepted", alice.line() == "OK WHO alice LOGGED_IN")
    alice.send("x" * 600 + "\n")
    check("600-character line -> 401", alice.line().startswith("ERR 401"))
    check("... the connection stays open and usable", alice.cmd("WHO") == "OK WHO alice LOGGED_IN")
    alice.send("y" * 3000)
    check("3000 bytes without newline -> a single 401", alice.line().startswith("ERR 401"))
    check("... no second 401 while the rest is skipped", alice.silent(0.3))
    alice.send("\nWHO\n")
    check("... after the newline the next command works", alice.line() == "OK WHO alice LOGGED_IN")

    print("leaving")
    check("bob QUIT -> OK BYE", bob.cmd("QUIT") == "OK BYE")
    check("bob's connection is closed by the server", bob.line() == "<EOF>")
    check("alice receives EVT LEFT bob", alice.line() == "EVT LEFT bob")
    bob.close()

    carol = login("carol")
    check("alice receives EVT JOIN carol", alice.line() == "EVT JOIN carol")
    carol.abort()                            # crashed client: TCP reset, no QUIT
    check("crashed client: alice receives EVT LEFT carol", alice.line() == "EVT LEFT carol")
    dave = login("dave")
    alice.line()                             # EVT JOIN dave
    dave.close()                             # silent disconnection (FIN)
    check("closed client: alice receives EVT LEFT dave", alice.line() == "EVT LEFT dave")
    again = login("bob")
    check("a name is free again after its owner left", True)
    alice.line()                             # EVT JOIN bob
    again.close()
    alice.line()                             # EVT LEFT bob

    print("a client that quits right after sending (writes to a closed socket)")
    for i in range(5):
        c = login("tmp%d" % i)
        c.send("LIST\nLIST\nLIST\n")
        c.close()
    time.sleep(0.5)
    while alice.line(0.2) is not None:
        pass
    check("server still answers after 5 abrupt clients", alice.cmd("WHO") == "OK WHO alice LOGGED_IN")
    head, n, names = list_entries(alice.cmd("LIST"))
    check("no ghost client left in LIST", n == 1 and names == {"alice:FREE"})

    print("capacity")
    alice.close()
    time.sleep(0.4)
    crowd = [Client() for _ in range(20)]
    for c in crowd:
        c.cmd("WHO")                         # forces the server to have registered each connection
    extra = Client()
    check("21st connection: ERR 501", extra.line() == "ERR 501 server full")
    check("... then closed", extra.line() == "<EOF>")
    check("the 20 first clients are unaffected", crowd[0].cmd("LOGIN full1") == "OK LOGIN full1")
    names = ["u%02d" % i for i in range(1, 20)]
    for c, name in zip(crowd[1:], names):
        c.cmd("LOGIN " + name)
    crowd[0].drain()
    big = crowd[0].cmd("LIST")
    check("LIST with 20 clients fits in one line (%d bytes)" % len(big), big.startswith("OK LIST 20 ") and len(big) < 512)
    for c in crowd:
        c.close()
    time.sleep(0.4)
    last = Client()
    check("after everybody left, a new client is accepted", last.cmd("LOGIN last") == "OK LOGIN last")
    last.close()

    print("long names in LIST")
    many = [login(("n%02d_" % i) + "x" * 12) for i in range(20)]      # 16-character names
    many[0].drain()
    reply = many[0].cmd("LIST")
    check("20 names of 16 characters: LIST is %d bytes (< 512)" % len(reply), reply.startswith("OK LIST 20") and len(reply) < 512)
    for c in many:
        c.close()
    time.sleep(0.3)

    print("shutdown")
    server.send_signal(signal.SIGINT)
    try:
        code = server.wait(timeout=3)
    except subprocess.TimeoutExpired:
        server.kill()
        code = -999
    out, err = server.communicate()
    check("CTRL-C: the server stops cleanly (exit code 0)", code == 0)
    check("... and says so", "stopped" in out)
    bad = [l for l in err.splitlines() if "Sanitizer" in l or "runtime error" in l]
    check("no sanitizer report on the server's stderr", not bad)
    if bad:
        print("\n".join(bad))

    print("\n%d checks, %d failed: %s" % (checks, failures, "SOME TESTS FAIL" if failures else "ALL TESTS PASS"))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())