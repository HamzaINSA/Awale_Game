#!/usr/bin/env python3
"""End-to-end test of the server: real TCP connections, exactly what `nc` does but scripted.

    python3 test_srv.py [./server] [port]

Starts the server itself, plays scenarios, stops it, and reports.
"""
import os
import signal
import socket
import shutil
import subprocess
import sys
import tempfile
import time

SERVER = sys.argv[1] if len(sys.argv) > 1 else "./server"
PORT = int(sys.argv[2]) if len(sys.argv) > 2 else 9777

SAVEDIR = tempfile.mkdtemp(prefix="awale_saves_")      # where the server saves the finished games
CLIENT = os.path.join(os.path.dirname(os.path.abspath(SERVER)), "client")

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
        r_ben, r_ann = ben.line(), ann.line()                        # each player hears his own new rating
        check("after EVT OVER each player receives EVT RATING %d 1000 <new>" % game_id,
              (r_ben or "").startswith("EVT RATING %d 1000 " % game_id) and (r_ann or "").startswith("EVT RATING %d 1000 " % game_id))
        check("after the game ben is back in the lobby", ben.cmd("WHO") == "OK WHO ben LOGGED_IN")
        check("ann too", ann.cmd("WHO") == "OK WHO ann LOGGED_IN")
        check("MOVE after the game -> 403", (ann.cmd("MOVE 7") or "").startswith("ERR 403"))
        entries = list_entries(alice.cmd("LIST"))[2]
        check("LIST: everybody FREE again", entries == {"alice:FREE", "ann:FREE", "ben:FREE"})
        check("they can play again: CHALLENGE works", ann.cmd("CHALLENGE ben") == "OK CHALLENGE ben")
        check("ben receives EVT CHALLENGE ann", ben.line() == "EVT CHALLENGE ann")
        check("... and can REFUSE it", ben.cmd("REFUSE") == "OK REFUSE")
    return ann, ben


class Game:
    """What the test knows about one game. `names[0]` is player1 (pits 1-6, the one who ACCEPTED),
    `names[1]` is player2 (pits 7-12, the challenger)."""

    def __init__(self, game_id, name1, client1, name2, client2, first):
        self.id = game_id
        self.names = (name1, name2)
        self.clients = {name1: client1, name2: client2}
        self.turn = first                    # name of the player who must play next
        self.over = None                     # (line seen by player1, line seen by player2) once finished
        self.last_board = None               # last EVT BOARD, split into words
        self.ratings = {}                    # name -> the EVT RATING line he received at the end
        self.moves = []                      # the pits played (what the save file must contain)
        self.boards_ok = True                # every board was identical for both players and carried our id


def start_game(challenger, cname, accepter, aname):
    """cname challenges aname, aname accepts: returns the Game (every step is checked)."""
    check("%s challenges %s" % (cname, aname), challenger.cmd("CHALLENGE " + aname) == "OK CHALLENGE " + aname)
    check("%s receives EVT CHALLENGE %s" % (aname, cname), accepter.line() == "EVT CHALLENGE " + cname)
    reply = accepter.cmd("ACCEPT")
    accepted = (reply or "").startswith("OK ACCEPT ")
    check("%s accepts" % aname, accepted)
    game_id = int(reply.split()[2]) if accepted else 0
    start, board = accepter.line(), accepter.line()
    check("%s receives the same START and BOARD" % cname, challenger.line() == start and challenger.line() == board)
    parts = (start or "").split()
    check("EVT START %d %s %s <first>" % (game_id, aname, cname), parts[:5] == ["EVT", "START", str(game_id), aname, cname])
    first = parts[5] if len(parts) == 6 else aname
    return Game(game_id, aname, accepter, cname, challenger, first)


def bot_move(g, rng):
    """Plays ONE move of game g for the player whose turn it is: the first legal pit of a shuffled list.
    Reads the reply and the board of both players, and the EVT OVER if the move ended the game.
    Returns False if something unexpected happened (the caller stops)."""
    me_name = g.turn
    you_name = g.names[1] if me_name == g.names[0] else g.names[0]
    me, you = g.clients[me_name], g.clients[you_name]
    pits = list(range(1, 7)) if me_name == g.names[0] else list(range(7, 13))
    rng.shuffle(pits)

    for pit in pits:
        reply = me.cmd("MOVE %d" % pit)
        if reply == "OK MOVE %d" % pit:
            break
        if not (reply or "").startswith(("ERR 304", "ERR 305")):      # empty pit / starvation: try the next one
            check("game %d: unexpected reply to MOVE %d: %r" % (g.id, pit, reply), False)
            return False
    else:
        check("game %d: no legal pit although the game is not over" % g.id, False)
        return False
    g.moves.append(pit)

    b_me, b_you = me.line(), you.line()
    g.boards_ok = g.boards_ok and b_me == b_you and (b_me or "").startswith("EVT BOARD %d " % g.id)
    g.last_board = (b_me or "").split()

    over_me, over_you = me.line(0.02), you.line(0.02)               # EVT OVER follows the board at once
    if over_me is not None or over_you is not None:
        g.over = (over_me, over_you)
        g.ratings = {me_name: me.line(0.3), you_name: you.line(0.3)}     # EVT RATING <id> <old> <new>, one each
    else:
        g.turn = g.last_board[-1]
    return True


def check_over(g):
    """EVT OVER of a finished game: same line for both, scores of the last board, best score wins."""
    check("game %d: both players receive the same EVT OVER" % g.id, g.over[0] == g.over[1])
    words = (g.over[0] or "").split()
    s1, s2 = int(g.last_board[15]), int(g.last_board[16])
    expected = "WIN " + g.names[0] if s1 > s2 else "WIN " + g.names[1] if s2 > s1 else "DRAW"
    check("game %d: EVT OVER with scores %d-%d and result '%s'" % (g.id, s1, s2, expected),
          " ".join(words[:5]) == "EVT OVER %d %d %d" % (g.id, s1, s2) and " ".join(words[5:]) == expected)


def parallel_games_scenario(alice):
    """Two games played at the same time, move by move, to the end. When the first one ends, the
    other must go on untouched, and the two freed players start a third game. Returns the 4 clients."""
    import random
    print("two games at the same time")
    rng = random.Random(11)
    p = [login("p%d" % i) for i in range(1, 5)]
    for c in [alice] + p:
        c.drain()                                        # EVT JOIN ...

    game_a = start_game(p[0], "p1", p[1], "p2")
    check("game A started: p3 and p4 receive nothing", p[2].silent(0.1) and p[3].silent(0.1))
    game_b = start_game(p[2], "p3", p[3], "p4")
    check("game B started: p1 and p2 receive nothing", p[0].silent(0.1) and p[1].silent(0.1))
    check("the two games have different ids (%d, %d)" % (game_a.id, game_b.id), game_a.id != game_b.id)
    entries = list_entries(alice.cmd("LIST"))[2]
    check("LIST: the 4 players are BUSY", entries == {"alice:FREE", "p1:BUSY", "p2:BUSY", "p3:BUSY", "p4:BUSY"})

    games = [game_a, game_b]
    third_started = False
    moves = 0
    while any(g.over is None for g in games) and moves < 4000:
        for g in list(games):
            if g.over is not None:
                continue
            if not bot_move(g, rng):
                return p
            moves += 1
            if g.over is None:
                continue

            check_over(g)
            if third_started:
                continue
            third_started = True                         # the first game to end: look at the other one
            for other in games:
                if other is not g:
                    for name in other.names:
                        check("game %d ended: %s is still IN_GAME" % (g.id, name),
                              other.clients[name].cmd("WHO") == "OK WHO %s IN_GAME" % name)
            for name in g.names:
                check("game %d ended: %s is back in the lobby" % (g.id, name),
                      g.clients[name].cmd("WHO") == "OK WHO %s LOGGED_IN" % name)
            third = start_game(g.clients[g.names[1]], g.names[1], g.clients[g.names[0]], g.names[0])
            check("the third game has a new id (%d)" % third.id, third.id not in (game_a.id, game_b.id))
            games.append(third)

    check("every game ended before 4000 moves", all(g.over is not None for g in games))
    check("all boards were identical for both players and carried the right game id",
          all(g.boards_ok for g in games))
    check("alice (lobby) never received any game event", alice.silent(0.2))
    entries = list_entries(alice.cmd("LIST"))[2]
    check("LIST: everybody FREE again", entries == {"alice:FREE", "p1:FREE", "p2:FREE", "p3:FREE", "p4:FREE"})
    return p


def many_games_scenario():
    """20 clients = 10 games = every slot of the game table, with a few moves played in each."""
    import random
    print("10 games at the same time")
    rng = random.Random(3)
    names = ["m%02d" % i for i in range(20)]
    cl = [login(n) for n in names]
    for c in cl:
        c.drain()

    games = [start_game(cl[i], names[i], cl[i + 1], names[i + 1]) for i in range(0, 20, 2)]
    check("10 games, 10 different ids", len({g.id for g in games}) == 10)
    entries = list_entries(cl[0].cmd("LIST"))[2]
    check("LIST: the 20 players are BUSY", entries == {n + ":BUSY" for n in names})

    ok = True
    for _ in range(6):                                   # 6 moves in each game, interleaved
        for g in games:
            if g.over is None:
                ok = bot_move(g, rng) and ok
    check("6 moves in each of the 10 games went fine", ok)
    check("every board was identical for both players and carried the right game id",
          all(g.boards_ok for g in games))
    check("nobody received a line from another game (all clients silent)",
          all(c.silent(0.02) for c in cl))
    return cl


def abort_scenario(alice):
    """A player leaves in the middle of a game (crash, QUIT, both at once, pending challenge)."""
    print("disconnection in a game")
    d = [login("d%d" % i) for i in range(1, 9)]
    for c in [alice] + d:
        c.drain()

    # 1. crash (TCP reset): the opponent gets EVT OVER ... ABORT then EVT LEFT
    g = start_game(d[0], "d1", d[1], "d2")                  # d2 accepted: player1
    d[0].drain(); d[1].drain(); alice.drain()
    d[0].abort()
    over = d[1].line()
    check("crash: opponent gets 'EVT OVER %d <s1> <s2> ABORT d1' (got %r)" % (g.id, over),
          over is not None and over.startswith("EVT OVER %d " % g.id) and over.endswith(" ABORT d1"))
    check("crash: then EVT LEFT d1", d[1].line() == "EVT LEFT d1")
    check("crash: alice (lobby) gets EVT LEFT d1 only", alice.line() == "EVT LEFT d1" and alice.silent(0.2))
    check("crash: opponent is LOGGED_IN again", d[1].cmd("WHO") == "OK WHO d2 LOGGED_IN")
    check("crash: MOVE now refused (403)", d[1].cmd("MOVE 1").startswith("ERR 403"))
    check("crash: LIST shows d2 FREE and no d1", list_entries(alice.cmd("LIST"))[2] >= {"d2:FREE"}
          and "d1:FREE" not in list_entries(alice.cmd("LIST"))[2])

    # 2. QUIT in game
    for c in d[2:]:
        c.drain()                                           # EVT LEFT d1 ...
    g2 = start_game(d[3], "d4", d[2], "d3")
    d[2].drain(); d[3].drain(); alice.drain()
    check("QUIT in game: OK BYE (not 403)", d[3].cmd("QUIT") == "OK BYE")
    check("QUIT in game: then the connection is closed", d[3].line() == "<EOF>")
    over = d[2].line()
    check("QUIT in game: opponent gets '... ABORT d4' (got %r)" % over,
          over is not None and over.startswith("EVT OVER %d " % g2.id) and over.endswith(" ABORT d4"))
    check("QUIT in game: then EVT LEFT d4", d[2].line() == "EVT LEFT d4")
    check("QUIT in game: opponent LOGGED_IN", d[2].cmd("WHO") == "OK WHO d3 LOGGED_IN")

    # 3. the survivor can play again right away (the game slot and the state were freed)
    for c in (alice, d[1], d[2]):
        c.drain()                                           # EVT LEFT d4 ...
    g3 = start_game(d[2], "d3", d[1], "d2")
    check("the two survivors play a new game (new id %d)" % g3.id, g3.id not in (g.id, g2.id))

    # 4. pending challenge + disconnection: the target gets 206 on ACCEPT
    for c in (d[1], d[2], d[4], d[5], alice):
        c.drain()
    check("d5 challenges d6", d[4].cmd("CHALLENGE d6") == "OK CHALLENGE d6")
    check("d6 receives the challenge", d[5].line() == "EVT CHALLENGE d5")
    d[4].close()
    time.sleep(0.2)
    check("challenger left: d6 gets EVT LEFT d5", d[5].line() == "EVT LEFT d5")
    check("challenger left: ACCEPT -> 206", d[5].cmd("ACCEPT").startswith("ERR 206"))

    # 5. both players leave at the same time: the server survives
    for c in (d[1], d[2], d[5], d[6], d[7], alice):
        c.drain()
    g4 = start_game(d[6], "d7", d[7], "d8")
    d[6].abort(); d[7].abort()
    time.sleep(0.3)
    alice.drain()
    check("both left: the server still answers", alice.cmd("WHO") == "OK WHO alice LOGGED_IN")
    left = list_entries(alice.cmd("LIST"))[2]
    check("both left: neither d7 nor d8 in LIST", not any(n.startswith(("d7", "d8")) for n in left))

    for c in (d[0], d[1], d[2], d[5]):
        c.close()
    time.sleep(0.3)
    alice.drain()


def table_leak_scenario():
    """Fill the 10-game table, close every client in game, then fill it again: games must be freed."""
    print("game table is freed after disconnections")
    for rnd in (1, 2):
        names = ["t%d_%02d" % (rnd, i) for i in range(20)]
        cl = [login(n) for n in names]
        for c in cl:
            c.drain()
        games = [start_game(cl[i], names[i], cl[i + 1], names[i + 1]) for i in range(0, 20, 2)]
        check("round %d: 10 games started (ids %d..%d)" % (rnd, games[0].id, games[-1].id),
              len({g.id for g in games}) == 10)
        for c in cl:
            c.abort()
        time.sleep(0.6)


def msg_scenario(alice):
    """MSG: private chat in the lobby and during a game."""
    print("MSG")
    m = [login("m%d" % i) for i in range(1, 5)]
    for c in [alice] + m:
        c.drain()

    # lobby
    check("lobby: OK MSG m2", m[0].cmd("MSG m2 hello, want a game ?") == "OK MSG m2")
    check("lobby: m2 receives EVT MSG m1 ...", m[1].line() == "EVT MSG m1 hello, want a game ?")
    check("lobby: nobody else receives it", m[2].silent(0.1) and alice.silent(0.1) and m[0].silent(0.1))
    check("spaces inside the text are kept, the trailing ones removed",
          m[0].cmd("MSG m2 a   b    c   ") == "OK MSG m2" and m[1].line() == "EVT MSG m1 a   b    c")
    check("lowercase verb works", m[1].cmd("msg m1 re") == "OK MSG m1" and m[0].line() == "EVT MSG m2 re")
    check("a text that looks like a command stays a text",
          m[0].cmd("MSG m2 QUIT now") == "OK MSG m2" and m[1].line() == "EVT MSG m1 QUIT now")

    # errors
    check("unknown user -> 201", m[0].cmd("MSG nobody hi").startswith("ERR 201"))
    check("no text -> 404", m[0].cmd("MSG m2").startswith("ERR 404"))
    check("blanks only -> 404", m[0].cmd("MSG m2    ").startswith("ERR 404"))
    check("no argument at all -> 402", m[0].cmd("MSG").startswith("ERR 402"))
    check("to yourself -> 404", m[0].cmd("MSG m1 hi me").startswith("ERR 404"))
    check("accent -> 404", m[0].cmd("MSG m2 h\u00e9llo".encode("utf-8").decode("latin-1")).startswith("ERR 404"))
    check("tab -> 404", m[0].cmd("MSG m2 a\tb").startswith("ERR 404"))
    check("400 characters accepted", m[0].cmd("MSG m2 " + "x" * 400) == "OK MSG m2")
    check("... and delivered whole", m[1].line() == "EVT MSG m1 " + "x" * 400)
    check("401 characters -> 404", m[0].cmd("MSG m2 " + "x" * 401).startswith("ERR 404"))
    check("nothing was delivered by the errors", m[1].silent(0.2))
    check("before LOGIN -> 403", Client().cmd("MSG m1 hi").startswith("ERR 403"))

    # during a game
    g = start_game(m[0], "m1", m[1], "m2")
    check("in game: OK MSG to the opponent", m[0].cmd("MSG m2 good luck") == "OK MSG m2")
    check("in game: opponent receives it", m[1].line() == "EVT MSG m1 good luck")
    check("in game: OK MSG to somebody in the lobby", m[0].cmd("MSG m3 hi lobby") == "OK MSG m3")
    check("in game: the lobby receives it", m[2].line() == "EVT MSG m1 hi lobby")
    check("lobby -> player in game: OK MSG", m[2].cmd("MSG m2 are you there") == "OK MSG m2")
    check("... received by the player in game", m[1].line() == "EVT MSG m3 are you there")
    check("the game is not disturbed (still IN_GAME)", m[0].cmd("WHO") == "OK WHO m1 IN_GAME")
    check("MOVE still works after chat (reply is OK or a rule error, not 403)",
          not m[0].cmd("MOVE 1").startswith("ERR 403"))

    # a user who left cannot be written to
    m[3].close()
    time.sleep(0.2)
    m[2].drain()
    check("user who left -> 201", m[2].cmd("MSG m4 are you there ?").startswith("ERR 201"))

    for c in m[:3]:
        c.close()
    time.sleep(0.3)
    alice.drain()


def watch_scenario(alice):
    """GAMES / WATCH / UNWATCH: spectators."""
    import random
    print("GAMES / WATCH")
    rng = random.Random(5)
    names = ["a1", "a2", "b1", "b2", "s1", "s2", "s3", "c1"]
    a1, a2, b1, b2, s1, s2, s3, c1 = [login(n) for n in names]
    for c in [alice, a1, a2, b1, b2, s1, s2, s3, c1]:
        c.drain()

    check("GAMES with no game: 'OK GAMES 0'", s1.cmd("GAMES") == "OK GAMES 0")
    check("UNWATCH while watching nothing -> 208", s1.cmd("UNWATCH").startswith("ERR 208"))
    check("WATCH unknown game -> 207", s1.cmd("WATCH 999").startswith("ERR 207"))
    check("WATCH 0 -> 207", s1.cmd("WATCH 0").startswith("ERR 207"))
    check("WATCH abc -> 402", s1.cmd("WATCH abc").startswith("ERR 402"))
    check("WATCH without argument -> 402", s1.cmd("WATCH").startswith("ERR 402"))

    ga = start_game(a1, "a1", a2, "a2")                  # a2 accepted: player1
    check("GAMES: one game 'id:a2:a1'", s1.cmd("GAMES") == "OK GAMES 1 %d:a2:a1" % ga.id)
    check("GAMES is allowed to a player in game too", a1.cmd("GAMES") == "OK GAMES 1 %d:a2:a1" % ga.id)
    check("a player cannot WATCH (403)", a1.cmd("WATCH %d" % ga.id).startswith("ERR 403"))
    check("a player cannot UNWATCH (403)", a1.cmd("UNWATCH").startswith("ERR 403"))

    # two spectators of game A
    check("s1 WATCH -> OK WATCH", s1.cmd("WATCH %d" % ga.id) == "OK WATCH %d" % ga.id)
    board = s1.line() or ""
    check("s1 receives the board at once (%s)" % board,
          board.startswith("EVT BOARD %d 4 4 4 4 4 4 4 4 4 4 4 4 0 0 " % ga.id) and board.split()[-1] == ga.turn)
    check("s2 WATCH -> OK WATCH + the same board", s2.cmd("WATCH %d" % ga.id) == "OK WATCH %d" % ga.id and s2.line() == board)
    check("a spectator stays LOGGED_IN", s1.cmd("WHO") == "OK WHO s1 LOGGED_IN")
    check("LIST: a spectator is FREE", "s1:FREE" in list_entries(alice.cmd("LIST"))[2])

    ok = True
    for _ in range(4):
        ok = bot_move(ga, rng) and ok
        line = " ".join(ga.last_board)
        check("spectators receive the same board as the players", s1.line() == line and s2.line() == line)
    check("4 moves went fine", ok)
    check("nobody else (lobby, other players) receives anything",
          alice.silent(0.1) and b1.silent(0.05) and c1.silent(0.05))

    # UNWATCH
    check("s2 UNWATCH -> OK", s2.cmd("UNWATCH") == "OK UNWATCH")
    check("s2 UNWATCH again -> 208", s2.cmd("UNWATCH").startswith("ERR 208"))
    bot_move(ga, rng)
    check("after UNWATCH: s1 still receives the board", s1.line() == " ".join(ga.last_board))
    check("... and s2 receives nothing", s2.silent(0.1))

    # a second game: WATCH replaces the first one
    gb = start_game(b1, "b1", b2, "b2")
    check("GAMES: two games", sorted(s3.cmd("GAMES").split()[3:]) == sorted(["%d:a2:a1" % ga.id, "%d:b2:b1" % gb.id])
          and s3.cmd("GAMES").startswith("OK GAMES 2 "))
    check("s1 WATCH game B replaces game A", s1.cmd("WATCH %d" % gb.id) == "OK WATCH %d" % gb.id)
    check("... and receives the board of B", (s1.line() or "").startswith("EVT BOARD %d " % gb.id))
    bot_move(ga, rng)
    check("move in game A: s1 (now on B) receives nothing", s1.silent(0.1))
    bot_move(gb, rng)
    check("move in game B: s1 receives its board", s1.line() == " ".join(gb.last_board))

    # a spectator leaves: nothing breaks
    check("s3 WATCH B", s3.cmd("WATCH %d" % gb.id) == "OK WATCH %d" % gb.id and (s3.line() or "").startswith("EVT BOARD"))
    s3.abort()
    time.sleep(0.2)
    for c in (a1, a2, b1, b2, s1, s2, c1, alice):
        c.drain()                                        # EVT LEFT s3
    ok = bot_move(gb, rng)
    check("a spectator crashed: the game goes on", ok and s1.line() == " ".join(gb.last_board))
    alice.drain()

    # a spectator who is challenged and accepts stops watching
    check("c1 challenges s1 (who watches B)", c1.cmd("CHALLENGE s1") == "OK CHALLENGE s1")
    check("s1 receives the challenge", s1.line() == "EVT CHALLENGE c1")
    reply = s1.cmd("ACCEPT")
    check("s1 accepts: OK ACCEPT", reply.startswith("OK ACCEPT "))
    s1.drain(); c1.drain()
    bot_move(gb, rng)
    check("s1 plays game C: it no longer receives game B", s1.silent(0.1))

    # game A is aborted: the spectators get ABORT, then stop watching
    s2.cmd("WATCH %d" % ga.id); s2.drain()
    a1.drain(); a2.drain()
    check("s2 watches A again", True)
    a1.abort()
    over = s2.line()
    check("spectator of an aborted game: EVT OVER ... ABORT a1 (got %r)" % over,
          over is not None and over.startswith("EVT OVER %d " % ga.id) and over.endswith(" ABORT a1"))
    check("... then EVT LEFT a1", s2.line() == "EVT LEFT a1")
    check("... and he watches nothing any more (UNWATCH -> 208)", s2.cmd("UNWATCH").startswith("ERR 208"))
    check("WATCH on the aborted game -> 207", s2.cmd("WATCH %d" % ga.id).startswith("ERR 207"))

    # game B played to the end: spectator receives EVT OVER, then watches nothing
    for c in (b1, b2, s1, c1, a2, alice):
        c.drain()                                        # EVT LEFT a1
    s2.cmd("WATCH %d" % gb.id); s2.drain()
    moves = 0
    while gb.over is None and moves < 4000:
        if not bot_move(gb, rng):
            break
        moves += 1
    check("game B ended", gb.over is not None)
    if gb.over is not None:
        check_over(gb)
        got = []
        while True:
            l = s2.line(0.2)
            if l is None:
                break
            got.append(l)
        check("spectator s2 received every board of B (%d lines)" % len(got),
              len(got) >= 2 and all(l.startswith("EVT BOARD %d " % gb.id) for l in got[:-1]))
        check("... the last two lines are the final board and EVT OVER",
              got[-2:] == [" ".join(gb.last_board), gb.over[0]])
        check("... then UNWATCH -> 208", s2.cmd("UNWATCH").startswith("ERR 208"))
        check("GAMES: only game C is left", s2.cmd("GAMES").startswith("OK GAMES 1 "))

    for c in (a2, b1, b2, s1, s2, c1):
        c.close()
    time.sleep(0.4)
    alice.drain()


def bio_scenario(alice):
    """BIO ADD / CLEAR / GET."""
    print("BIO")
    x, y = login("bx"), login("by")
    for c in (alice, x, y):
        c.drain()

    check("empty bio: 'OK BIO bx 0'", y.cmd("BIO GET bx") == "OK BIO bx 0")
    check("ADD 1 -> OK BIO 1", x.cmd("BIO ADD Student at INSA") == "OK BIO 1")
    check("ADD 2 keeps inner spaces -> OK BIO 2", x.cmd("BIO ADD Plays   every day") == "OK BIO 2")
    check("lowercase 'bio add' works", x.cmd("bio add third line") == "OK BIO 3")
    check("GET by another user", y.cmd("BIO GET bx") == "OK BIO bx 3 Student at INSA|Plays   every day|third line")
    check("GET your own bio", x.cmd("BIO GET bx").startswith("OK BIO bx 3 "))
    check("the other user's bio is still empty", x.cmd("BIO GET by") == "OK BIO by 0")
    check("nobody received anything (no event)", alice.silent(0.1) and y.silent(0.1))

    # errors
    check("'|' in a line -> 404", x.cmd("BIO ADD a|b").startswith("ERR 404"))
    check("ADD without text -> 404", x.cmd("BIO ADD").startswith("ERR 404"))
    check("ADD blanks only -> 404", x.cmd("BIO ADD    ").startswith("ERR 404"))
    check("accent -> 404", x.cmd("BIO ADD h\u00e9").startswith("ERR 404"))
    check("40 characters accepted", x.cmd("BIO ADD " + "x" * 40) == "OK BIO 4")
    check("41 characters -> 404", x.cmd("BIO ADD " + "x" * 41).startswith("ERR 404"))
    check("GET unknown user -> 201", x.cmd("BIO GET nobody").startswith("ERR 201"))
    check("GET without name -> 402", x.cmd("BIO GET").startswith("ERR 402"))
    check("GET with two words -> 402", x.cmd("BIO GET by extra").startswith("ERR 402"))
    check("CLEAR with an argument -> 402", x.cmd("BIO CLEAR now").startswith("ERR 402"))
    check("BIO alone -> 402", x.cmd("BIO").startswith("ERR 402"))
    check("unknown sub-command -> 402", x.cmd("BIO REMOVE 1").startswith("ERR 402"))
    check("BIO before LOGIN -> 403", Client().cmd("BIO GET bx").startswith("ERR 403"))

    # full: 10 lines max
    for i in range(5, 11):
        check("ADD line %d -> OK BIO %d" % (i, i), x.cmd("BIO ADD line %d" % i) == "OK BIO %d" % i)
    check("11th line -> 105", x.cmd("BIO ADD one too many").startswith("ERR 105"))
    check("... the bio still has 10 lines", x.cmd("BIO GET bx").split()[3] == "10")

    # the worst reply fits in one line (< 512 bytes), also with a 16-character name
    z = login("z" * 16)
    x.drain(); y.drain()                                 # EVT JOIN zzzz...
    for i in range(10):
        z.cmd("BIO ADD " + chr(ord("a") + i) * 40)
    big = y.cmd("BIO GET " + "z" * 16)
    check("worst case: 10 lines of 40 characters, a reply of %d bytes (< 512)" % len(big),
          big.startswith("OK BIO " + "z" * 16 + " 10 ") and len(big) < 512 and big.count("|") == 9)
    z.close()
    time.sleep(0.2)
    x.drain(); y.drain()                                 # EVT LEFT zzzz...

    # CLEAR
    check("CLEAR -> OK BIO 0", x.cmd("BIO CLEAR") == "OK BIO 0")
    check("after CLEAR the bio is empty", y.cmd("BIO GET bx") == "OK BIO bx 0")
    check("ADD after CLEAR starts again at 1", x.cmd("BIO ADD fresh start") == "OK BIO 1")

    # during a game
    g = start_game(x, "bx", y, "by")
    check("in game: ADD allowed", x.cmd("BIO ADD in game") == "OK BIO 2")
    check("in game: GET allowed", y.cmd("BIO GET bx") == "OK BIO bx 2 fresh start|in game")
    check("the game is not disturbed (WHO)", x.cmd("WHO") == "OK WHO bx IN_GAME")
    y.close()
    time.sleep(0.2)
    x.drain()

    # the bio is lost with the connection
    x.close()
    time.sleep(0.3)
    x2 = login("bx")
    check("after reconnection the bio is empty", x2.cmd("BIO GET bx") == "OK BIO bx 0")
    x2.close()
    time.sleep(0.3)
    alice.drain()


def save_scenario(alice):
    """Finished games are saved, aborted ones are not, and ./client --replay replays a save."""
    import random
    print("saved games and replay")
    rng = random.Random(21)
    p, q = login("sv1"), login("sv2")
    for c in (alice, p, q):
        c.drain()

    before = set(os.listdir(SAVEDIR))
    g = start_game(p, "sv1", q, "sv2")                  # sv2 accepted: player1
    moves = 0
    while g.over is None and moves < 4000:
        if not bot_move(g, rng):
            break
        moves += 1
    check("the game ended (%d moves)" % len(g.moves), g.over is not None)
    if g.over is None:
        return
    check_over(g)

    new = sorted(set(os.listdir(SAVEDIR)) - before)
    check("exactly one new save file (%s)" % new, len(new) == 1 and new[0].endswith("_%d.txt" % g.id))
    if len(new) != 1:
        return
    path = os.path.join(SAVEDIR, new[0])
    text = open(path).read()
    lines = text.split("\n")
    s1, s2 = int(g.last_board[15]), int(g.last_board[16])
    result = "WIN " + g.names[0] if s1 > s2 else "WIN " + g.names[1] if s2 > s1 else "DRAW"
    check("save file: header, game id, players (sv2 = player1)",
          lines[0:4] == ["AWALE-SAVE 1", "game %d" % g.id, "player1 sv2", "player2 sv1"])
    check("save file: the moves are exactly the pits we played", lines[5] == "moves " + " ".join(map(str, g.moves)))
    check("save file: scores and result", lines[6] == "score %d %d" % (s1, s2) and lines[7] == "result " + result)
    check("save file: first is 0 or 1", lines[4] in ("first 0", "first 1"))
    check("save file: nothing after the result line", lines[8:] == [""])

    # offline replay
    run = subprocess.run([CLIENT, "--replay", path], stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=20)
    check("./client --replay: exit code 0", run.returncode == 0)
    check("... it shows every move (%d)" % len(g.moves), ("--- move %d/%d:" % (len(g.moves), len(g.moves))) in run.stdout)
    check("... and ends with the score and the result of EVT OVER",
          ("End of the game: %d-%d, %s" % (s1, s2, result)) in run.stdout)

    # a corrupted save is detected
    bad = os.path.join(SAVEDIR, "corrupted.txt")
    first_pit = g.moves[0]
    other_side = 7 if first_pit <= 6 else 1
    with open(bad, "w") as f:
        f.write(text.replace("moves %d " % first_pit, "moves %d " % other_side, 1))
    run = subprocess.run([CLIENT, "--replay", bad], stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=20)
    check("corrupted save (first move changed): exit code 1 and a message", run.returncode == 1 and "Corrupted" in run.stdout)
    with open(bad, "w") as f:
        f.write("not a save\n")
    run = subprocess.run([CLIENT, "--replay", bad], stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=20)
    check("a file that is not a save: exit code 1", run.returncode == 1 and "not a valid save" in run.stderr)
    run = subprocess.run([CLIENT, "--replay", os.path.join(SAVEDIR, "missing.txt")], stdin=subprocess.DEVNULL,
                         capture_output=True, text=True, timeout=20)
    check("a missing file: exit code 1", run.returncode == 1)
    os.remove(bad)

    # an aborted game is NOT saved
    for c in (alice, p, q):
        c.drain()
    before = set(os.listdir(SAVEDIR))
    g2 = start_game(p, "sv1", q, "sv2")
    bot_move(g2, rng)
    bot_move(g2, rng)
    p.abort()
    over = q.line()
    check("aborted game: the opponent gets ABORT", over is not None and over.endswith(" ABORT sv1"))
    time.sleep(0.3)
    check("aborted game: no file written", set(os.listdir(SAVEDIR)) == before)

    q.close()
    time.sleep(0.3)
    alice.drain()


def privacy_scenario(alice):
    """PRIVATE / FRIEND: private games are invisible to strangers, spectators are removed."""
    import random
    print("PRIVATE / FRIEND")
    rng = random.Random(21)
    pa, pb, f, x = [login(n) for n in ("pa", "pb", "pf", "px")]
    everyone = [alice, pa, pb, f, x]
    for c in everyone:
        c.drain()

    # --- the commands
    check("PRIVATE alone: reports the mode (OFF)", pa.cmd("PRIVATE") == "OK PRIVATE OFF")
    check("PRIVATE ON", pa.cmd("PRIVATE ON") == "OK PRIVATE ON")
    check("PRIVATE alone: ON now", pa.cmd("PRIVATE") == "OK PRIVATE ON")
    check("lowercase 'private off'", pa.cmd("private off") == "OK PRIVATE OFF")
    check("PRIVATE maybe -> 402", pa.cmd("PRIVATE maybe").startswith("ERR 402"))
    check("PRIVATE ON OFF -> 402", pa.cmd("PRIVATE ON OFF").startswith("ERR 402"))
    check("PRIVATE before LOGIN -> 403", Client().cmd("PRIVATE ON").startswith("ERR 403"))

    check("FRIEND LIST: empty", pa.cmd("FRIEND LIST") == "OK FRIEND 0")
    check("FRIEND ADD unknown user -> 201", pa.cmd("FRIEND ADD nobody").startswith("ERR 201"))
    check("FRIEND ADD yourself -> 404", pa.cmd("FRIEND ADD pa").startswith("ERR 404"))
    check("FRIEND ADD pf", pa.cmd("FRIEND ADD pf") == "OK FRIEND 1")
    check("FRIEND ADD pf twice: harmless", pa.cmd("FRIEND ADD pf") == "OK FRIEND 1")
    check("FRIEND LIST: pf", pa.cmd("FRIEND LIST") == "OK FRIEND 1 pf")
    check("FRIEND DEL somebody who is not a friend: harmless", pa.cmd("FRIEND DEL px") == "OK FRIEND 1")
    check("FRIEND DEL pf", pa.cmd("FRIEND DEL pf") == "OK FRIEND 0")
    check("the lists are per user (pb has no friend)", pb.cmd("FRIEND LIST") == "OK FRIEND 0")
    check("FRIEND -> 402", pa.cmd("FRIEND").startswith("ERR 402"))
    check("FRIEND ADD without name -> 402", pa.cmd("FRIEND ADD").startswith("ERR 402"))
    check("FRIEND ADD two names -> 402", pa.cmd("FRIEND ADD pf px").startswith("ERR 402"))
    check("FRIEND LIST extra -> 402", pa.cmd("FRIEND LIST now").startswith("ERR 402"))
    check("FRIEND REMOVE -> 402", pa.cmd("FRIEND REMOVE pf").startswith("ERR 402"))
    check("FRIEND before LOGIN -> 403", Client().cmd("FRIEND LIST").startswith("ERR 403"))

    # --- the list is limited to 10
    fill = [login("q%02d" % i) for i in range(10)]
    for c in everyone + fill:
        c.drain()
    ok = all(pa.cmd("FRIEND ADD q%02d" % i) == "OK FRIEND %d" % (i + 1) for i in range(10))
    check("10 friends added", ok)
    check("the 11th -> 106", pa.cmd("FRIEND ADD pf").startswith("ERR 106"))
    reply = pa.cmd("FRIEND LIST")
    check("FRIEND LIST with 10 friends fits in one line (%d bytes)" % len(reply),
          reply.startswith("OK FRIEND 10 q00 q01") and len(reply) < 512)
    check("an old friend can be added again when full", pa.cmd("FRIEND ADD q03") == "OK FRIEND 10")
    for i in range(10):
        pa.cmd("FRIEND DEL q%02d" % i)
    check("all deleted", pa.cmd("FRIEND LIST") == "OK FRIEND 0")
    for c in fill:
        c.close()
    time.sleep(0.3)
    for c in everyone:
        c.drain()

    # --- a private game is invisible to strangers
    check("pa: PRIVATE ON", pa.cmd("PRIVATE ON") == "OK PRIVATE ON")
    check("pa adds pf", pa.cmd("FRIEND ADD pf") == "OK FRIEND 1")
    g = start_game(pa, "pa", pb, "pb")
    for c in everyone:
        c.drain()
    entry = "%d:pb:pa" % g.id
    check("the players see their game in GAMES", pa.cmd("GAMES") == "OK GAMES 1 " + entry and pb.cmd("GAMES") == "OK GAMES 1 " + entry)
    check("a friend sees it", f.cmd("GAMES") == "OK GAMES 1 " + entry)
    check("a stranger does not: OK GAMES 0", x.cmd("GAMES") == "OK GAMES 0")
    check("... nor the lobby (alice)", alice.cmd("GAMES") == "OK GAMES 0")
    check("a stranger WATCH -> 207 (as if the game did not exist)", x.cmd("WATCH %d" % g.id).startswith("ERR 207"))
    check("a friend WATCH -> OK", f.cmd("WATCH %d" % g.id) == "OK WATCH %d" % g.id and (f.line() or "").startswith("EVT BOARD"))
    bot_move(g, rng)
    check("the friend receives the boards", f.line() == " ".join(g.last_board))
    check("the stranger receives nothing", x.silent(0.1))

    # --- the other player's private mode counts too: pb private, pf is not his friend
    check("pb: PRIVATE ON", pb.cmd("PRIVATE ON") == "OK PRIVATE ON")
    check("the friend of pa is removed: EVT UNWATCH %d" % g.id, f.line() == "EVT UNWATCH %d" % g.id)
    check("... and he watches nothing any more (UNWATCH -> 208)", f.cmd("UNWATCH").startswith("ERR 208"))
    check("the game disappears from his GAMES", f.cmd("GAMES") == "OK GAMES 0")
    check("pb adds pf", pb.cmd("FRIEND ADD pf") == "OK FRIEND 1")
    check("the friend of both can watch again", f.cmd("WATCH %d" % g.id) == "OK WATCH %d" % g.id and (f.line() or "").startswith("EVT BOARD"))

    # --- FRIEND DEL during the game removes the friend
    check("pa: FRIEND DEL pf", pa.cmd("FRIEND DEL pf") == "OK FRIEND 0")
    check("pf is removed at once", f.line() == "EVT UNWATCH %d" % g.id)
    check("pf WATCH -> 207 again", f.cmd("WATCH %d" % g.id).startswith("ERR 207"))
    check("the players received no EVT UNWATCH", pa.silent(0.1) and pb.silent(0.1))

    # --- PRIVATE ON during a game removes the strangers who already watch
    check("pa: PRIVATE OFF, pb: PRIVATE OFF", pa.cmd("PRIVATE OFF") == "OK PRIVATE OFF" and pb.cmd("PRIVATE OFF") == "OK PRIVATE OFF")
    check("a game with two public players: the stranger watches", x.cmd("WATCH %d" % g.id) == "OK WATCH %d" % g.id)
    x.drain()
    check("pa: PRIVATE ON", pa.cmd("PRIVATE ON") == "OK PRIVATE ON")
    check("the stranger who already watched is removed", x.line() == "EVT UNWATCH %d" % g.id)
    bot_move(g, rng)
    check("he no longer receives the boards", x.silent(0.1))

    # --- a private game is not saved on the server, a public one is
    before = set(os.listdir(SAVEDIR))
    moves = 0
    while g.over is None and moves < 4000:
        if not bot_move(g, rng):
            break
        moves += 1
    check("the private game ended", g.over is not None)
    time.sleep(0.3)
    check("a private game is NOT saved", set(os.listdir(SAVEDIR)) == before)
    for c in everyone:
        c.drain()

    check("pa: PRIVATE OFF, pb: PRIVATE OFF (the mode lasts after the game)",
          pa.cmd("PRIVATE") == "OK PRIVATE ON" and pa.cmd("PRIVATE OFF") == "OK PRIVATE OFF" and pb.cmd("PRIVATE OFF") == "OK PRIVATE OFF")
    g2 = start_game(pa, "pa", pb, "pb")
    moves = 0
    while g2.over is None and moves < 4000:
        if not bot_move(g2, rng):
            break
        moves += 1
    time.sleep(0.3)
    check("control: the same game in public mode IS saved", len(set(os.listdir(SAVEDIR)) - before) == 1)

    # --- everything is lost with the connection
    pa.cmd("PRIVATE ON")
    pa.cmd("FRIEND ADD pf")
    pa.close()
    time.sleep(0.3)
    pa = login("pa")
    check("after reconnection: public mode", pa.cmd("PRIVATE") == "OK PRIVATE OFF")
    check("after reconnection: no friend", pa.cmd("FRIEND LIST") == "OK FRIEND 0")

    for c in (pa, pb, f, x):
        c.close()
    time.sleep(0.4)
    alice.drain()


ELO_EXPECTED = {}                      # name -> "<rating> <wins> <losses> <draws>", checked again after a restart


def elo_scenario(alice):
    """Elo: rated games, RANK / RATING, aborted games are not rated."""
    import random
    print("Elo ranking")
    rng = random.Random(33)
    e1, e2 = login("er1"), login("er2")
    for c in (alice, e1, e2):
        c.drain()

    check("RATING of a connected player who never played: 1000", e1.cmd("RATING er2") == "OK RATING er2 1000 0 0 0")
    check("RATING of an unknown user -> 201", e1.cmd("RATING nobody").startswith("ERR 201"))
    check("RATING without argument -> 402", e1.cmd("RATING").startswith("ERR 402"))
    check("RATING with two arguments -> 402", e1.cmd("RATING er1 er2").startswith("ERR 402"))
    check("RANK with an argument -> 402", e1.cmd("RANK now").startswith("ERR 402"))
    check("RANK / RATING before LOGIN -> 403", Client().cmd("RANK").startswith("ERR 403") and Client().cmd("RATING er1").startswith("ERR 403"))

    g = start_game(e1, "er1", e2, "er2")
    moves = 0
    while g.over is None and moves < 4000:
        if not bot_move(g, rng):
            break
        moves += 1
    check("the game ended", g.over is not None)
    if g.over is None:
        return
    check_over(g)
    winner = g.over[0].split()[-1] if g.over[0].split()[-2] == "WIN" else None
    exp = {"er1": 1000, "er2": 1000}
    if winner:
        exp[winner] = 1016
        exp["er2" if winner == "er1" else "er1"] = 984
    for name in ("er1", "er2"):
        check("%s receives EVT RATING %d 1000 %d" % (name, g.id, exp[name]), g.ratings.get(name) == "EVT RATING %d 1000 %d" % (g.id, exp[name]))
    check("the total of the ratings is unchanged (2000)", exp["er1"] + exp["er2"] == 2000)
    check("nobody else received an EVT RATING", alice.silent(0.1))

    wins = {n: int(n == winner) for n in exp}
    losses = {n: int(winner is not None and n != winner) for n in exp}
    draws = {n: int(winner is None) for n in exp}
    for name in exp:
        ELO_EXPECTED[name] = "%d %d %d %d" % (exp[name], wins[name], losses[name], draws[name])
        check("RATING %s" % name, e1.cmd("RATING " + name) == "OK RATING %s %s" % (name, ELO_EXPECTED[name]))

    reply = e1.cmd("RANK").split()
    entries = [e.split(":") for e in reply[3:]]
    check("RANK: 'OK RANK <n> ...' with n <= 10 entries (%s)" % " ".join(reply[:3]),
          reply[:2] == ["OK", "RANK"] and int(reply[2]) == len(entries) and 1 <= len(entries) <= 10)
    check("RANK: every entry is name:rating:wins:losses:draws", all(len(e) == 5 and all(x.lstrip("-").isdigit() for x in e[1:]) for e in entries))
    ratings = [int(e[1]) for e in entries]
    check("RANK: sorted by rating, best first", ratings == sorted(ratings, reverse=True))
    check("RANK: the first one is consistent with RATING", e1.cmd("RATING " + entries[0][0]) == "OK RATING " + " ".join(entries[0]))

    path = os.path.join(SAVEDIR, "ratings.txt")
    lines = open(path).read().split("\n") if os.path.exists(path) else []
    check("the ratings file exists with its header", lines[:1] == ["AWALE-RATINGS 1"])
    for name in exp:
        check("ratings file: line of %s" % name, ("%s %s" % (name, ELO_EXPECTED[name])) in lines)

    # an aborted game is not rated
    for c in (alice, e1, e2):
        c.drain()
    g2 = start_game(e1, "er1", e2, "er2")
    bot_move(g2, rng)
    e1.abort()
    over = e2.line()
    check("aborted game: the opponent gets ABORT", over is not None and over.endswith(" ABORT er1"))
    check("aborted game: then EVT LEFT, and NO EVT RATING", e2.line() == "EVT LEFT er1" and e2.silent(0.3))
    check("aborted game: nothing changed for er2", e2.cmd("RATING er2") == "OK RATING er2 %s" % ELO_EXPECTED["er2"])
    e2.close()
    time.sleep(0.3)
    alice.drain()


class ClientProcess:
    """The real ./client program, driven through pipes (its output is line buffered)."""

    def __init__(self):
        import select as _select
        self._select = _select
        self.proc = subprocess.Popen([CLIENT, "127.0.0.1", str(PORT)], stdin=subprocess.PIPE,
                                     stdout=subprocess.PIPE, bufsize=0)

    def send(self, text):
        self.proc.stdin.write((text + "\n").encode())

    def read(self, timeout=0.4):
        out = b""
        while self._select.select([self.proc.stdout], [], [], timeout)[0]:
            data = os.read(self.proc.stdout.fileno(), 4096)
            if not data:
                break
            out += data
        return out.decode()

    def kill(self):
        self.proc.kill()
        self.proc.wait()


def client_display_scenario(alice):
    """The board printed by ./client names the players and their pits. The old display always said
    'tour : joueur 0', so a challenger who started thought he owned pits 1-6."""
    print("board display of ./client")
    seen = set()
    for attempt in range(14):
        na, nb = "dp%da" % attempt, "dp%db" % attempt              # na challenges, nb accepts (nb = player1)
        a, b = ClientProcess(), ClientProcess()
        a.send("LOGIN " + na); b.send("LOGIN " + nb)
        time.sleep(0.3); a.read(); b.read()
        a.send("CHALLENGE " + nb); time.sleep(0.3); a.read(); b.read()
        b.send("ACCEPT"); time.sleep(0.4)
        out_a, out_b = a.read(), b.read()

        who = "challenger" if "c'est a vous de jouer" in out_a else "accepter" if "c'est a vous de jouer" in out_b else None
        check("exactly one of the two displays says it is his turn (%s starts)" % who,
              who is not None and not ("c'est a vous de jouer" in out_a and "c'est a vous de jouer" in out_b))
        for name, out in ((na, out_a), (nb, out_b)):
            check("%s sees the labelled rows (%s: cases 7 a 12, %s: cases 1 a 6)" % (name, na, nb),
                  ("%s (cases 7 a 12) : 0 points" % na) in out and ("%s (cases 1 a 6) : 0 points" % nb) in out)
        check("the challenger is told he plays pits 7-12", ("Vous etes %s : vous jouez les cases 7 a 12" % na) in out_a)
        check("the accepter is told he plays pits 1-6", ("Vous etes %s : vous jouez les cases 1 a 6" % nb) in out_b)
        check("the real turn is named with its pits",
              ("Tour de %s (cases 7 a 12)" % na) in out_a if who == "challenger" else ("Tour de %s (cases 1 a 6)" % nb) in out_a)

        mover, other, pit, mover_range = (a, b, 9, "7 a 12") if who == "challenger" else (b, a, 3, "1 a 6")
        mover.send("MOVE %d" % pit)
        time.sleep(0.3)
        out_mover, out_other = mover.read(), other.read()
        check("the player flagged 'c'est a vous' (cases %s) can play pit %d: OK MOVE" % (mover_range, pit), ("OK MOVE %d" % pit) in out_mover)
        check("afterwards the OTHER display says it is his turn", "c'est a vous de jouer" in out_other and "c'est a vous de jouer" not in out_mover)
        seen.add(who)

        if len(seen) == 2 and attempt >= 1:
            # a spectator learns the names from GAMES
            sp = ClientProcess()
            sp.send("LOGIN spect%d" % attempt); time.sleep(0.3); sp.read()
            sp.send("GAMES"); time.sleep(0.3)
            games = sp.read()
            game_id = int(games.split("OK GAMES")[1].split()[1].split(":")[0]) if "OK GAMES 1" in games else 0
            sp.send("WATCH %d" % game_id); time.sleep(0.4)
            view = sp.read()
            check("a spectator also sees names and pits on the rows",
                  ("%s (cases 7 a 12)" % na) in view and ("%s (cases 1 a 6)" % nb) in view)
            check("a spectator is not told 'c'est a vous' nor 'Vous etes'", "c'est a vous" not in view and "Vous etes" not in view)
            sp.kill()
            for c in (a, b):
                c.kill()
            time.sleep(0.3)
            break
        for c in (a, b):
            c.kill()
        time.sleep(0.3)
    check("both cases were seen: the challenger starts and the accepter starts", seen == {"challenger", "accepter"})
    time.sleep(0.3)
    alice.drain()


def main():
    server = subprocess.Popen([SERVER, str(PORT), SAVEDIR], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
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

    abort_scenario(alice)
    msg_scenario(alice)
    watch_scenario(alice)
    bio_scenario(alice)
    save_scenario(alice)
    privacy_scenario(alice)
    elo_scenario(alice)
    client_display_scenario(alice)

    four = parallel_games_scenario(alice)
    for c in four:
        c.close()
    time.sleep(0.3)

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

    twenty = many_games_scenario()
    for c in twenty:
        c.close()
    time.sleep(0.5)

    table_leak_scenario()

    print("long names in LIST")
    many = [login(("n%02d_" % i) + "x" * 12) for i in range(20)]      # 16-character names
    many[0].drain()
    reply = many[0].cmd("LIST")
    check("20 names of 16 characters: LIST is %d bytes (< 512)" % len(reply), reply.startswith("OK LIST 20") and len(reply) < 512)
    for c in many:
        c.close()
    time.sleep(0.3)

    print("restart: the ratings are kept")
    server.send_signal(signal.SIGINT)
    try:
        server.wait(timeout=3)
    except subprocess.TimeoutExpired:
        server.kill()
    first_out, _ = server.communicate()
    check("first run: the server logged the saved games", "saved in " + SAVEDIR in first_out)
    server = subprocess.Popen([SERVER, str(PORT), SAVEDIR], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    for _ in range(50):
        try:
            socket.create_connection(("127.0.0.1", PORT), timeout=0.2).close()
            break
        except OSError:
            time.sleep(0.1)
    time.sleep(0.2)
    back = login("back")
    for name, expected in ELO_EXPECTED.items():
        check("after the restart: RATING %s = %s" % (name, expected), back.cmd("RATING " + name) == "OK RATING %s %s" % (name, expected))
    back.close()
    time.sleep(0.2)

    bad_dir = tempfile.mkdtemp(prefix="awale_badratings_")
    with open(os.path.join(bad_dir, "ratings.txt"), "w") as f:
        f.write("this is not a ratings file\n")
    refused = subprocess.run([SERVER, str(PORT + 1), bad_dir], capture_output=True, text=True, timeout=5)
    check("an invalid ratings file: the server refuses to start (exit code 1)", refused.returncode == 1 and "cannot start" in refused.stderr)
    check("... and does not overwrite it", open(os.path.join(bad_dir, "ratings.txt")).read() == "this is not a ratings file\n")
    shutil.rmtree(bad_dir, ignore_errors=True)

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
    check("the server said where it saves the games", "saved in " + SAVEDIR in out)
    shutil.rmtree(SAVEDIR, ignore_errors=True)
    if bad:
        print("\n".join(bad))

    print("\n%d checks, %d failed: %s" % (checks, failures, "SOME TESTS FAIL" if failures else "ALL TESTS PASS"))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())