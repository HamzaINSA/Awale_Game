# Networked Awalé — multiplayer game server and terminal client in C

A TCP game server for **Awalé** (Oware, a traditional African mancala game) written in C, with a
terminal client. Several games run at the same time on a single-process server built around `select()`.

Built as the network programming lab project (TP 2/3/4) of the 4th year Computer Science program
(4IF) at INSA Lyon.

## Highlights

- **Concurrent multiplayer server** in plain C and POSIX sockets: up to 20 connected clients and
  10 simultaneous games, handled by a single `select()` event loop (no threads, no locks).
- **Custom text protocol** with requests, `OK`/`ERR` responses and asynchronous `EVT` events, fully
  specified in [`protocol.md`](protocol.md).
- **Server-authoritative game logic**: every rule is checked on the server; the client only sends a pit number.
- **Features beyond the basic game**: private messages, player bios, spectator mode, private mode
  with friend lists, **Elo ranking**, saved games and **offline replay**.
- **Tested**: unit tests for the pure modules and an end-to-end Python test suite that opens real TCP
  connections (including abrupt disconnections and server restarts).
- No external libraries, no dynamic allocation (fixed-size tables), compiles with `-Wall -Wextra` and no warnings.

## Features

| Feature | Commands | Summary |
|---|---|---|
| **Login and lobby** | `LOGIN`, `LIST`, `WHO`, `QUIT` | log in under a name, see who is online and who is available |
| **Challenges** | `CHALLENGE`, `ACCEPT`, `REFUSE` | propose a game, accept or refuse it |
| **Games** | `MOVE` | play a pit; the board is sent to both players after every move; several games at once |
| **End of game** | (events) | win, draw, or forfeit when a player leaves; abrupt disconnections handled cleanly |
| **Private messages** | `MSG` | write to another player, in the lobby or during a game |
| **Bio** | `BIO ADD`, `BIO CLEAR`, `BIO GET` | a short self-introduction other players can read |
| **Spectator mode** | `GAMES`, `WATCH`, `UNWATCH` | list running games and follow one |
| **Private mode and friends** | `PRIVATE`, `FRIEND` | restrict your games to your friends |
| **Elo ranking** | `RANK`, `RATING` (+ `EVT RATING` event) | ratings updated after each game and stored on disk |
| **Saved games and replay** | (automatic) and `./client --replay <file>` | finished games are saved to text files and can be replayed offline |

## Requirements

- A POSIX system. Developed and tested on **macOS** (`clang` invoked as `gcc`); the code only uses standard POSIX calls.
- A C compiler (`gcc` or `clang`) and `make`.
- **Python 3**, only for the end-to-end test `test_srv.py` (not needed to build or play).

No external libraries: only the standard math library is linked (`-lm`, for the Elo computation).

## Build

```bash
make            # builds both programs: ./server and ./client
```

| Command | Effect |
|---|---|
| `make` or `make all` | builds `server` and `client` (`-Wall -Wextra -g`, no warnings expected) |
| `make clean` | removes object files (`*.o`, `*.d`) |
| `make fclean` | `clean` + removes the executables |
| `make re` | `fclean` then `all` |
| `make test` | builds and runs the unit tests |

## Run

### Server

```bash
./server [port [save_directory]]
```

| Argument | Default | Role |
|---|---|---|
| `port` | `9999` | TCP listening port |
| `save_directory` | `saves` | directory for finished games and the Elo ranking (created if needed) |

Examples: `./server` (port 9999), `./server 9777`, `./server 9777 my_games`. Stop with **CTRL-C**.

### Client

```bash
./client <ip_address> <port>       # play
./client --replay <game_file>      # replay a saved game offline (no server needed)
```

Up to 20 clients can connect at the same time, from the same machine or from another machine using
the server's IP address. Because the protocol is plain text, `nc 127.0.0.1 9777` can replace the client.

## Quick start (2 minutes)

1. Terminal 1: `./server 9777`
2. Terminal 2: `./client 127.0.0.1 9777`, then `LOGIN alice`
3. Terminal 3: `./client 127.0.0.1 9777`, then `LOGIN bob` (alice sees `EVT JOIN bob` appear on its own)
4. alice: `CHALLENGE bob`; bob: `ACCEPT` — the board is displayed for both players
5. The player whose turn it is plays `MOVE <pit>` (bob: pits 1 to 6, alice: pits 7 to 12)

## Tests

```bash
make test                       # unit tests: network (line buffer), protocol, tables, save files, Elo
python3 test_srv.py ./server 9900   # end-to-end test (~1 minute): starts the server itself on port 9900
```

`test_srv.py` opens real TCP connections and runs every scenario: login, challenges, simultaneous
games, abrupt disconnections, messages, bios, spectators, private mode, saving and replay, Elo
ranking, server restart. It prints `ALL TESTS PASS` when everything is correct.

## Code organization

Each module has a single responsibility and only depends on lower-level modules:

| Files | Role |
|---|---|
| `awale.c/.h` | pure game rules: board, move legality, sowing, captures, end of game. No networking. |
| `net.c/.h` | networking: socket creation, sending a line, splitting the TCP stream into lines (`line_buf_t`). Knows nothing about the game or the commands. |
| `protocol.c/.h` | protocol: pure functions (no I/O) that split a line into words, validate names and texts, and build responses (`format_board`, `format_over`…). |
| `client_mgr.c/.h` | table of connected clients (20 fixed slots): state, name, pending challenges, bio, friends, watched game. |
| `game_mgr.c/.h` | table of running games (10 fixed slots): players, moves played. |
| `save.c/.h` | saving a finished game to a text file, strict parsing and replay. |
| `elo.c/.h` | Elo ranking: formula, table of rated players, `ratings.txt` file. |
| `server.c` | `select()` loop, command table, one `cmd_xxx` function per command. |
| `client.c` | `select()` loop on the keyboard and the socket, board rendering, `--replay` mode. |

## Design choices

- **One process, one `select()` loop**: no threads, so no locks and no races between clients. Enough
  for 20 clients. A client that leaves is only marked "dead" during the loop and removed afterwards,
  so the table being iterated is never modified.
- **Text protocol, one line per message (`\n`)**: TCP is a byte stream with no message boundaries, so a
  per-client buffer splits on `\n` (one read can bring several lines or half a line). Plain text makes
  everything testable with `nc` and easy to debug.
- **Three message families**: requests (client → server), `OK`/`ERR` responses (one per request) and
  `EVT` events (sent unsolicited). The client listens to both the keyboard and the socket so events
  arrive in real time.
- **The server is the only authority**: all rules are checked server-side (`awale.c`); the client only sends a pit number.
- **Fixed-size tables, no `malloc`**: 20 clients, 10 games, 100 rated players. No memory leaks possible,
  and predictable behavior when full (`ERR 501 server full`).
- **Pure functions** (`protocol.c`, `elo.c`, `save.c`): testable without the network; covered by unit
  tests, the rest by `test_srv.py`.
- **Validate before acting**: each command is checked in order — client state, arguments, then game
  rules — with a precise error code (see [`protocol.md`](protocol.md)).
- **Safe writes**: the ranking is written to a temporary file and then renamed; an invalid ranking file
  prevents the server from starting instead of being overwritten.

## Documentation

| Document | Content |
|---|---|
| `README.md` (this file) | overview, build and run instructions, code organization |
| [`MANUAL.md`](MANUAL.md) | user manual: every feature, server side and client side (in French) |
| [`protocol.md`](protocol.md) | full protocol specification (in French) |
| [`DEMO.md`](DEMO.md) | 10-minute demo walkthrough of every feature (in French) |
