# PROGRESSION

> **Where I stopped:** _(update at the end of every session — one line)_
> Tasks 1.1 to 3.6 done (server, client, extensions). Next: README (3.7), clean build (3.8), demo (3.9), email (3.10).

Architecture and command reference live in `README.md` and `PROTOCOL.md`.

---

## Session 1 — Foundations

- [x] **1.1** Write `PROTOCOL.md`: command list, reply codes, error codes.
- [x] **1.2** `Makefile` with `-Wall -Wextra -g` and a `clean` target.
- [x] **1.3** `awale.c` / `.h`: board, move legality, sowing, capture, score, ASCII print.
      No network code in this file.
- [x] **1.4** Test the engine with a throwaway `main`: play a full game in the console.
- [x] **1.5** `net.c`: `create_server_socket()`, `send_line()`.
- [x] **1.6** `server.c`: `select()` loop accepting several clients.
      Test: two `nc 127.0.0.1 9999` connect at the same time.
- [x] **1.7** `recv_line()`: per-client buffer, cut on `\n`.
- [x] **1.8** Commands `LOGIN`, `LIST`, `QUIT`.
      Test: two `nc` see each other in `LIST`.

---

## Session 2 — The game over the network

- [x] **2.1** `CHALLENGE` / `ACCEPT` / `REFUSE`, random first player.
- [x] **2.2** `MOVE`: validate through `awale.c`, broadcast the board to both players.
- [x] **2.3** Full game playable between two `nc`, with end detection and winner.
- [x] **2.4** Several simultaneous games.
- [x] **2.5** `client.c`: `select()` on stdin + socket, so incoming events are not missed.
- [x] **2.6** Clean disconnection: opponent notified, game closed, server stays up.
      Test: `CTRL-C` a client mid-game.

---

## Session 3 — Extensions, then demo

Do them in this order. Stop whenever time runs out.

- [x] **3.1** `MSG`: chat in lobby and in game.
- [x] **3.2** `GAMES` / `WATCH`: spectator mode.
- [x] **3.3** `BIO ADD` / `BIO CLEAR` / `BIO GET`.
- [x] **3.4** Save finished games to a file, replay them.
- [x] **3.5** Private mode / friend list (`PRIVATE`, `FRIEND`).
- [x] **3.6** Elo ranking (`RANK`, `RATING`, `EVT RATING`).

**Last hour — do not skip:**

- [ ] **3.7** `README.md`: build instructions + user manual (required for submission).
- [ ] **3.8** `make clean && make` on a fresh clone: zero warnings.
- [ ] **3.9** Write the demo script and rehearse it, timed, 10 minutes.
- [ ] **3.10** Email everything to `frederic.prost@insa-lyon.fr`, subject `[4IF-PR-TP-CR]`.