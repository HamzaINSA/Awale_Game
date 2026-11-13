#!/usr/bin/env python3
"""Demo helper: two bots play a whole game against the server, in a few seconds.

    python3 demo_bot.py [port] [name1] [name2]       (defaults: 9777 bot1 bot2)

name1 challenges name2, name2 accepts, then each plays the first legal pit of a shuffled list.
Prints the end of the game: EVT OVER, then the EVT RATING each bot received.
"""
import random
import socket
import sys

PORT = int(sys.argv[1]) if len(sys.argv) > 1 else 9777
NAME1 = sys.argv[2] if len(sys.argv) > 2 else "bot1"
NAME2 = sys.argv[3] if len(sys.argv) > 3 else "bot2"
MAX_MOVES = 400                # a normal game ends in about 60 to 130 moves


class Bot:
    def __init__(self, name):
        self.name = name
        self.sock = socket.create_connection(("127.0.0.1", PORT), timeout=3)
        self.buf = b""

    def line(self):
        while b"\n" not in self.buf:
            data = self.sock.recv(4096)
            if not data:
                raise SystemExit("%s: the server closed the connection" % self.name)
            self.buf += data
        text, self.buf = self.buf.split(b"\n", 1)
        return text.decode()

    def send(self, text):
        self.sock.sendall((text + "\n").encode())

    def reply(self, prefix=("OK", "ERR")):
        """The next OK/ERR line (events that arrive before it are skipped)."""
        while True:
            l = self.line()
            if l.startswith(prefix):
                return l


def main():
    a, b = Bot(NAME1), Bot(NAME2)
    for bot in (a, b):
        bot.send("LOGIN " + bot.name)
        r = bot.reply()
        if not r.startswith("OK"):
            raise SystemExit("%s: %s (is the name already used?)" % (bot.name, r))
    a.send("CHALLENGE " + NAME2)
    a.reply()
    b.send("ACCEPT")
    r = b.reply()
    if not r.startswith("OK ACCEPT"):
        raise SystemExit("ACCEPT failed: " + r)

    # who plays first and which pits belong to whom: b accepted = player1 = pits 1-6
    turn = None
    for bot in (a, b):                       # each one receives EVT START then the first EVT BOARD
        l = bot.line()
        while not l.startswith("EVT BOARD"):
            l = bot.line()
        turn = l.split()[-1]
    pits = {NAME2: list(range(1, 7)), NAME1: list(range(7, 13))}
    players = {NAME1: a, NAME2: b}
    rng = random.Random()

    over = None
    for _ in range(MAX_MOVES):
        me = players[turn]
        order = pits[turn][:]
        rng.shuffle(order)
        replies = []
        for pit in order:
            me.send("MOVE %d" % pit)
            r = me.reply()
            if r == "OK MOVE %d" % pit:
                break
            replies.append(r)
        else:
            raise SystemExit("no legal move for %s: %s" % (turn, replies))
        # both players receive the board, then maybe EVT OVER
        lines = {n: [] for n in players}
        for n, p in players.items():
            l = p.line()
            while not l.startswith("EVT BOARD"):
                l = p.line()
            lines[n].append(l)
        board = lines[NAME1][0]
        turn = board.split()[-1]
        a.sock.settimeout(0.02)       # EVT OVER follows the board at once
        try:
            l = a.line()
            if l.startswith("EVT OVER"):
                over = l
                break
        except socket.timeout:
            pass
        finally:
            a.sock.settimeout(3)
    if over is None:
        raise SystemExit("the game did not end in %d moves (the rules allow endless games): run it again" % MAX_MOVES)
    print(over)
    for n, p in players.items():
        while True:
            try:
                l = p.line()
            except socket.timeout:
                break
            if l.startswith("EVT OVER") and n == NAME2:
                continue
            if l.startswith("EVT RATING"):
                print("%s: %s" % (n, l))
                break


if __name__ == "__main__":
    main()
