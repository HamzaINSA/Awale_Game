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


def game_scenario(alice):
    """CHALLENGE / ACCEPT / REFUSE, then MOVE with every error, then a whole game played by a bot.

    `alice` is a third client that stays in the lobby the whole time.
    ben accepts, so ben is player1 (pits 1-6) and ann is player2 (pits 7-12).
    The first player is drawn at random by the server: the scenario works for both.
    """
    print("challenges")
    ann = login("ann")
    ben = login("ben")
    for c in (alice, ann, ben):
        c.drain()                                    # EVT JOIN ...

    check("CHALLENGE unknown user -> 201", (ann.cmd("CHALLENGE zed") or "").startswith("ERR 201"))
    check("CHALLENGE yourself -> 202", (ann.cmd("CHALLENGE ann") or "").startswith("ERR 202"))
    check("ACCEPT without challenge -> 206", (ann.cmd("ACCEPT") or "").startswith("ERR 206"))
    check("REFUSE without challenge -> 206", (ann.cmd("REFUSE") or "").startswith("ERR 206"))

    check("ann challenges ben -> OK", ann.cmd("CHALLENGE ben") == "OK CHALLENGE ben")
    check("ben receives EVT CHALLENGE ann", ben.line() == "EVT CHALLENGE ann")
    check("ann challenges again -> 204", (ann.cmd("CHALLENGE alice") or "").startswith("ERR 204"))
    check("alice challenges ben (already challenged) -> 205", (alice.cmd("CHALLENGE ben") or "").startswith("ERR 205"))
    check("ben refuses -> OK REFUSE", ben.cmd("REFUSE") == "OK REFUSE")
    check("ann receives EVT REFUSED ben", ann.line() == "EVT REFUSED ben")
    check("after a refusal ben has no pending challenge -> 206", (ben.cmd("ACCEPT") or "").startswith("ERR 206"))

    check("ann challenges ben again -> OK", ann.cmd("CHALLENGE ben") == "OK CHALLENGE ben")
    check("ben receives EVT CHALLENGE ann", ben.line() == "EVT CHALLENGE ann")

    print("accept")
    reply = ben.cmd("ACCEPT")
    check("ben accepts -> OK ACCEPT <id>", (reply or "").startswith("OK ACCEPT "))
    game_id = int(reply.split()[2]) if reply and reply.startswith("OK ACCEPT ") else 0
    start_ben, board_ben = ben.line(), ben.line()
    start_ann, board_ann = ann.line(), ann.line()
    check("both players receive the same EVT START", start_ben == start_ann)
    parts = (start_ben or "").split()
    first = parts[5] if len(parts) == 6 else "?"
    check("EVT START <id> ben ann <first>, first is ben or ann",
          parts[:5] == ["EVT", "START", str(game_id), "ben", "ann"] and first in ("ben", "ann"))
    new_board = "EVT BOARD %d 4 4 4 4 4 4 4 4 4 4 4 4 0 0 %s" % (game_id, first)
    check("both players receive the initial board", board_ben == new_board and board_ann == new_board)
    check("the lobby client receives nothing", alice.silent())

    check("alice cannot challenge a player in a game -> 203", (alice.cmd("CHALLENGE ben") or "").startswith("ERR 203"))
    check("alice (lobby) cannot MOVE -> 403", (alice.cmd("MOVE 1") or "").startswith("ERR 403"))
    entries = list_entries(alice.cmd("LIST"))[2]
    check("LIST shows BUSY for the players", entries == {"alice:FREE", "ann:BUSY", "ben:BUSY"})
    check("WHO in game", ben.cmd("WHO") == "OK WHO ben IN_GAME")

    print("moves")
    players = {"ben": ben, "ann": ann}
    second = "ann" if first == "ben" else "ben"
    mover, other = players[first], players[second]
    start_pit = {"ben": 1, "ann": 7}                 # first pit of each player's side
    a, b = start_pit[first], start_pit[second]

    check("not your turn -> 301", (other.cmd("MOVE %d" % b) or "").startswith("ERR 301"))
    check("MOVE 0 -> 302", (mover.cmd("MOVE 0") or "").startswith("ERR 302"))
    check("MOVE 13 -> 302", (mover.cmd("MOVE 13") or "").startswith("ERR 302"))
    check("MOVE -1 -> 302", (mover.cmd("MOVE -1") or "").startswith("ERR 302"))
    check("MOVE abc -> 402", (mover.cmd("MOVE abc") or "").startswith("ERR 402"))
    check("MOVE 3x -> 402", (mover.cmd("MOVE 3x") or "").startswith("ERR 402"))
    check("MOVE without argument -> 402", (mover.cmd("MOVE") or "").startswith("ERR 402"))
    check("MOVE 1 2 -> 402", (mover.cmd("MOVE 1 2") or "").startswith("ERR 402"))
    check("opponent's pit -> 303", (mover.cmd("MOVE %d" % b) or "").startswith("ERR 303"))
    check("errors changed nothing: nobody received a board", mover.silent() and other.silent())

    check("first move -> OK MOVE", mover.cmd("MOVE %d" % a) == "OK MOVE %d" % a)
    board = "EVT BOARD %d %s 0 0 %s" % (
        game_id, "0 5 5 5 5 4 4 4 4 4 4 4" if first == "ben" else "4 4 4 4 4 4 0 5 5 5 5 4", second)
    check("mover receives the new board", mover.line() == board)
    check("opponent receives the same board", other.line() == board)
    check("second move -> OK MOVE", other.cmd("MOVE %d" % b) == "OK MOVE %d" % b)
    board = "EVT BOARD %d 0 5 5 5 5 4 0 5 5 5 5 4 0 0 %s" % (game_id, first)
    check("opponent receives the board after the 2nd move", other.line() == board)
    check("mover receives it too", mover.line() == board)
    check("empty pit -> 304", (mover.cmd("MOVE %d" % a) or "").startswith("ERR 304"))

    print("a whole game (a bot plays the first legal pit of a shuffled list)")
    import random
    rng = random.Random(7)
    pits_of = {"ben": list(range(1, 7)), "ann": list(range(7, 13))}
    turn = first
    over = None
    boards_ok = True
    last_board = board.split()
    for _ in range(1500):
        me, you = players[turn], players["ann" if turn == "ben" else "ben"]
        order = pits_of[turn][:]
        rng.shuffle(order)
        played = False
        for pit in order:
            reply = me.cmd("MOVE %d" % pit)
            if reply == "OK MOVE %d" % pit:
                played = True
                break
            if not (reply or "").startswith(("ERR 304", "ERR 305")):
                check("bot: unexpected reply to MOVE %d: %r" % (pit, reply), False)
                return ann, ben
        if not played:
            check("bot: a player with no legal move should have ended the game", False)
            return ann, ben
        b_me, b_you = me.line(), you.line()
        boards_ok = boards_ok and b_me == b_you and (b_me or "").startswith("EVT BOARD %d " % game_id)
        over_me, over_you = me.line(0.02), you.line(0.02)
        if over_me is not None or over_you is not None:
            over = (over_me, over_you)
            last_board = (b_me or "").split()
            break
        turn = (b_me or "").split()[-1]
    check("both players always receive the same board", boards_ok)
    check("the game ends before 1500 moves", over is not None)

    if over is not None:
        check("both players receive the same EVT OVER", over[0] == over[1])
        o = (over[0] or "").split()
        s1, s2 = int(last_board[15]), int(last_board[16])
        expected = "WIN ben" if s1 > s2 else "WIN ann" if s2 > s1 else "DRAW"
        check("EVT OVER %d <s1> <s2> <result>: scores = last board, result = best score (%s)" % (game_id, expected),
              " ".join(o[:5]) == "EVT OVER %d %d %d" % (game_id, s1, s2) and " ".join(o[5:]) == expected)
        print("    game over:", over[0])
        check("after the game ben is back in the lobby", ben.cmd("WHO") == "OK WHO ben LOGGED_IN")
        check("ann too", ann.cmd("WHO") == "OK WHO ann LOGGED_IN")
        check("MOVE after the game -> 403", (ann.cmd("MOVE 7") or "").startswith("ERR 403"))
        entries = list_entries(alice.cmd("LIST"))[2]
        check("LIST: everybody FREE again", entries == {"alice:FREE", "ann:FREE", "ben:FREE"})
        check("they can play again: CHALLENGE works", ann.cmd("CHALLENGE ben") == "OK CHALLENGE ben")
        check("ben receives EVT CHALLENGE ann", ben.line() == "EVT CHALLENGE ann")
        check("... and can REFUSE it", ben.cmd("REFUSE") == "OK REFUSE")
    return ann, ben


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

    ann, ben = game_scenario(alice)
    ann.close()
    ben.close()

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