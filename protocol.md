# PROTOCOL — Awalé Game Server

Version 1.0. Plain-text, line-based, client/server protocol over TCP.

This document is the contract between `client.c` and `server.c`. Both are written
against it. It is also the reference used to test the server with `nc` before any
client exists.

---

## 1. Transport rules

| Rule | Value |
|------|-------|
| Transport | TCP (`SOCK_STREAM`) |
| Default port | 9999 |
| Message = | one line terminated by `\n` (LF) |
| Trailing `\r` | tolerated on input, stripped; never sent |
| Encoding | printable ASCII only (0x20–0x7E) + the terminating `\n` |
| Max line length | **512 bytes** including the `\n` |
| Verbs | case-insensitive (`LOGIN` = `login`) |
| Usernames | case-sensitive |
| Empty line | ignored, no reply |

A line longer than 512 bytes is an error: the server replies `ERR 401` and discards
input up to the next `\n`. It does **not** disconnect the client.

> **Why `\n` framing.** TCP is a byte stream with no message boundaries (a `send`
> does not match a `recv`). The application protocol must delimit messages itself.
> A newline delimiter is chosen over length-prefixing because all payloads are text,
> and because it allows testing the whole server with `nc` from day one.

---

## 2. Message grammar

```
<VERB> [<arg1>] [<arg2>] [<free text>]
```

- Arguments are separated by **one or more spaces**.
- Only the commands `MSG` and `BIO ADD` take a **free-text tail**: everything after
  their fixed arguments is one single argument, spaces included.
- Every other command splits on whitespace. Extra arguments are an error (`ERR 402`).

### Username rules

- 1 to 16 characters
- allowed: `A-Z`, `a-z`, `0-9`, `_`, `-`
- **no spaces** (this is what keeps the parser trivial)

### Free text rules

- 1 to 400 characters
- printable ASCII only

---

## 3. The three message families

| Family | Direction | Prefix | Triggered by |
|--------|-----------|--------|--------------|
| **Request** | client → server | a verb | the user typing a command |
| **Reply** | server → client | `OK` or `ERR` | answers the request just sent |
| **Event** | server → client | `EVT` | **nothing the client asked for**: an incoming challenge, the opponent's move, a chat message |

**This distinction is the reason the client must multiplex.** The client cannot simply
`write` then `read` the answer: an event may arrive at any moment, including while the
user is typing. The client runs `select()` on `stdin` and the socket.

Rules:
- A request produces **exactly one** `OK` or `ERR` line to its sender.
- Events are independent and may arrive at any time, to any client.
- `EVT` lines are never a reply to anything.

---

## 4. Client states

```
                 LOGIN
   CONNECTED ──────────────► LOGGED_IN ◄─────────────┐
       │                      │     ▲                │
       │                CHALLENGE    │ game over     │
       │                      ▼      │               │
       │                  (pending challenge)        │
       │                      │                      │
       │                   ACCEPT                    │
       │                      ▼                      │
       │                   IN_GAME ──────────────────┘
       │
       └── QUIT / disconnect ──► (removed)
```

- `CONNECTED` — socket open, no username yet. Only `LOGIN` and `QUIT` are accepted.
- `LOGGED_IN` — in the lobby. May challenge, chat, watch, read bios.
- `IN_GAME` — playing. May still chat and read bios, may **not** challenge or watch.

A pending challenge is a **flag**, not a state: the challenger stays `LOGGED_IN`.
Spectating is a **field** (`watching = game_id`), not a state: a spectator stays
`LOGGED_IN` and may be challenged.

Any command issued from the wrong state returns `ERR 403`.

---

## 5. Commands

### 5.1 Session

#### LOGIN

```
  Request : LOGIN <username>
  State   : CONNECTED
  Success : OK LOGIN <username>
  Errors  : 101 username already taken
            102 invalid username
            403 already logged in
  Effect  : CONNECTED -> LOGGED_IN
  Event   : EVT JOIN <username>   broadcast to every other logged-in client
```

#### QUIT

```
  Request : QUIT
  State   : any
  Success : OK BYE
  Effect  : the server closes the connection after sending the reply.
            If the client was in a game, the game is aborted (see 5.3).
  Event   : EVT LEFT <username>   broadcast to every other logged-in client
```

#### WHO

```
  Request : WHO
  State   : LOGGED_IN, IN_GAME
  Success : OK WHO <username> <state>
  Purpose : debugging. Returns the caller's own username and state.
```

### 5.2 Lobby

#### LIST

```
  Request : LIST
  State   : LOGGED_IN, IN_GAME
  Success : OK LIST <n> <user1>:<state1> <user2>:<state2> ...
  Note    : <n> is the number of entries. <state> is FREE or BUSY.
            BUSY means the player is currently in a game.
            The caller is included in the list.
  Example : OK LIST 3 alice:FREE bob:BUSY hamza:FREE
```

#### MSG

```
  Request : MSG <username> <text>
  State   : LOGGED_IN, IN_GAME
  Success : OK MSG <username>
  Errors  : 201 no such user
            404 empty message, invalid text (not 1-400 printable ASCII),
                or message to yourself
  Event   : EVT MSG <from> <text>   sent to the recipient
  Note    : <text> is the free-text tail, spaces included.
            Works in the lobby and during a game. The recipient always knows the
            sender from the <from> field, so there is nothing to disambiguate.
```

#### BIO

```
  Request : BIO ADD <text>
  State   : LOGGED_IN, IN_GAME
  Success : OK BIO <n>            <n> = number of lines now stored
  Errors  : 105 bio is full (10 lines max)
  Effect  : appends one line to the caller's bio

  Request : BIO CLEAR
  Success : OK BIO 0
  Effect  : erases the caller's bio

  Request : BIO GET <username>
  Success : OK BIO <username> <n> <line1>|<line2>|...
  Errors  : 201 no such user
  Note    : lines are joined with the '|' character, which is therefore
            forbidden inside a bio line (rejected with ERR 404).
            A bio line is 1 to 40 printable ASCII characters (not 400 like MSG):
            10 lines of 40 characters plus the separators and the reply prefix
            stay below the 512-byte line limit, so BIO GET is always ONE line.
```

> **Why `BIO ADD` line by line.** A multi-line input mode would require the server to
> leave the one-command-per-line model and track a sub-state per client. Appending one
> line per command keeps the parser uniform and costs nothing to the user.

### 5.3 Matchmaking

#### CHALLENGE

```
  Request : CHALLENGE <username>
  State   : LOGGED_IN, no pending challenge
  Success : OK CHALLENGE <username>
  Errors  : 201 no such user
            202 cannot challenge yourself
            203 target is already in a game
            204 you already have a pending challenge
            205 target already has a pending challenge
  Effect  : records a pending challenge from caller to target
  Event   : EVT CHALLENGE <from>   sent to the target
```

A pending challenge is cancelled if either player disconnects.

#### ACCEPT / REFUSE

```
  Request : ACCEPT
  State   : LOGGED_IN, a challenge is pending for the caller
  Success : OK ACCEPT <game_id>
  Errors  : 206 no pending challenge
  Effect  : both players -> IN_GAME, a game is created,
            the server draws the first player at random
  Events  : EVT START <game_id> <player1> <player2> <first_player>
              sent to both players (player1 owns pits 1-6, player2 owns pits 7-12)
            EVT BOARD ...   (see 5.4) sent to both players

  Request : REFUSE
  Success : OK REFUSE
  Errors  : 206 no pending challenge
  Event   : EVT REFUSED <username>   sent to the challenger
```

#### GAMES / WATCH / UNWATCH

```
  Request : GAMES
  State   : LOGGED_IN, IN_GAME
  Success : OK GAMES <n> <id1>:<p1>:<p2> <id2>:<p3>:<p4> ...
  Example : OK GAMES 2 1:alice:bob 2:carol:dave

  Request : WATCH <game_id>
  State   : LOGGED_IN (a player in a game cannot watch another game)
  Success : OK WATCH <game_id>
  Errors  : 207 no such game
            403 you are in a game
  Effect  : the caller is added to the game's spectator list
  Event   : EVT BOARD ...   sent immediately to the new spectator

  Request : UNWATCH
  Success : OK UNWATCH
  Errors  : 208 you are not watching any game
```

A client watches at most one game at a time. `WATCH` while already watching replaces
the previous one.

A game that the caller may not watch (see PRIVATE below) is **invisible**: it is absent
from `GAMES`, and `WATCH` answers `207` as if it did not exist, so that nothing leaks about
who plays whom. A player always sees his own game in `GAMES`.

#### PRIVATE / FRIEND

```
  Request : PRIVATE [ON|OFF]
  State   : LOGGED_IN, IN_GAME
  Success : OK PRIVATE ON | OK PRIVATE OFF      (PRIVATE alone only reports the mode)
  Errors  : 402 anything else than ON / OFF
  Effect  : while ON, my games can only be watched by the users of my friend list

  Request : FRIEND ADD <username>
  State   : LOGGED_IN, IN_GAME
  Success : OK FRIEND <n>              <n> = number of friends now (adding twice is harmless)
  Errors  : 201 no such user (he must be logged in now)
            404 you cannot add yourself
            106 friend list is full (10 max)

  Request : FRIEND DEL <username>
  Success : OK FRIEND <n>              (deleting someone who is not a friend is harmless)

  Request : FRIEND LIST
  Success : OK FRIEND <n> <name1> <name2> ...

  Event   : EVT UNWATCH <game_id>      sent to a spectator who may no longer watch the game
```

The rule: a game can be watched by X only if, **for each of its two players**, the private
mode is OFF or X is in that player's friend list. The friend list is **one-way** ("my friends
may watch my games") and says nothing about what the friend allows.

`PRIVATE ON` or `FRIEND DEL` during a game removes at once the spectators who lost the right
(`EVT UNWATCH <game_id>`, they watch nothing any more). A game where one of the players is
private **when it ends is not saved** on the server (see README).

Friend lists and the private mode are kept in memory and are lost when the user disconnects.
A username is not an identity (there is no password): once `bob` has left, anybody can log in
as `bob` and inherit his place in a friend list.

#### RANK / RATING (Elo)

```
  Request : RANK
  State   : LOGGED_IN, IN_GAME
  Success : OK RANK <n> <name>:<rating>:<wins>:<losses>:<draws> ...    the 10 best, best first
  Example : OK RANK 2 alice:1016:1:0:0 bob:984:0:1:0

  Request : RATING <username>
  State   : LOGGED_IN, IN_GAME
  Success : OK RATING <username> <rating> <wins> <losses> <draws>
  Errors  : 201 the user has never played a rated game and is not connected

  Event   : EVT RATING <game_id> <old> <new>   sent to EACH player after EVT OVER
            (his own old and new rating)
```

Every player starts at 1000. After a game that ended normally (win or draw) the two ratings are
recomputed with the Elo formula (K = 32; a draw counts for half a point); what one gains the other
loses. A game that ended with `ABORT` is **not rated**. The ratings are kept by the server in
`<save_dir>/ratings.txt` and survive a restart. A connected player who never played has 1000.

### 5.4 Playing

#### MOVE

```
  Request : MOVE <pit>
  State   : IN_GAME, and it is the caller's turn
  Success : OK MOVE <pit>
  Errors  : 301 not your turn
            302 pit out of range (1-12)
            303 this pit is not yours
            304 pit is empty
            305 illegal move (would starve the opponent)
            306 you are not in a game
  Events  : EVT BOARD ...     sent to both players and all spectators
            EVT OVER ...      if the move ends the game
```

Pits are numbered **1 to 12 absolutely**, counter-clockwise:

```
        player2 (pits 7-12)
     12   11   10    9    8    7
   +----+----+----+----+----+----+
   |    |    |    |    |    |    |
   +----+----+----+----+----+----+
   |    |    |    |    |    |    |
   +----+----+----+----+----+----+
      1    2    3    4    5    6
        player1 (pits 1-6)
```

Sowing goes `1 → 2 → ... → 12 → 1 → ...`.

> **Why absolute numbering.** Relative numbering (each player sees 1-6) would require
> a translation on every message, in both directions, and would make spectator display
> ambiguous. Absolute numbering means the server never translates anything.

#### BOARD event

```
  EVT BOARD <game_id> <p1> <p2> ... <p12> <score1> <score2> <turn_username>
  Example : EVT BOARD 1 4 4 0 5 5 5 4 4 4 4 4 4 0 0 bob
```

**The board is one line of numbers. Rendering is the client's job.** This keeps the
one-message-per-line invariant and keeps all display code out of the server.

#### GAME OVER event

```
  EVT OVER <game_id> <score1> <score2> <result>
  <result> : WIN <username> | DRAW | ABORT <username>
  Example  : EVT OVER 1 25 23 WIN alice
             EVT OVER 1 12 10 ABORT bob       (bob disconnected)
```

Sent to both players and all spectators. Both players return to `LOGGED_IN`,
spectators stop watching.

#### SHOW

```
  Request : SHOW
  State   : IN_GAME, or watching a game
  Success : OK SHOW, immediately followed by one EVT BOARD line
  Errors  : 403 you are neither playing nor watching
  Purpose : re-request the board after reconnecting or clearing the screen
```

---

## 6. Error codes

| Code | Meaning |
|------|---------|
| **1xx** | **session** |
| 101 | username already taken |
| 102 | invalid username |
| 105 | bio is full |
| 106 | friend list is full |
| **2xx** | **lobby and matchmaking** |
| 201 | no such user |
| 202 | cannot challenge yourself |
| 203 | target is already in a game |
| 204 | you already have a pending challenge |
| 205 | target already has a pending challenge |
| 206 | no pending challenge |
| 207 | no such game |
| 208 | not watching any game |
| **3xx** | **game** |
| 301 | not your turn |
| 302 | pit out of range |
| 303 | this pit is not yours |
| 304 | pit is empty |
| 305 | illegal move: would starve the opponent |
| **4xx** | **syntax and state** |
| 401 | line too long |
| 402 | malformed command |
| 403 | command not allowed in your current state |
| 404 | invalid argument |

Format: `ERR <code> <human readable message>`. The client may branch on the code; the
message is for the user and may change without breaking anything.

---

## 7. Game rules encoded by the server

The server is the only authority. The client never validates a move.

- 12 pits, 4 seeds each at start (48 seeds total).
- Sowing is counter-clockwise, one seed per pit.
- If a lap would reach 12 or more seeds, the **starting pit is skipped**.
- **Capture:** if the last seed lands in an opponent pit that then holds 2 or 3 seeds,
  those seeds are captured; capture continues backwards while the previous pit also
  belongs to the opponent and holds 2 or 3 seeds.
- **Starvation rule:** a move that would leave the opponent with no seeds is illegal
  if a legal alternative exists (`ERR 305`).
- **End of game:** a player reaching **25 points** wins. If a player has no legal move,
  the opponent captures all remaining seeds. 24–24 is a draw.

---

## 8. Example sessions

### 8.1 Login and lobby

```
C->S  LOGIN alice
S->C  OK LOGIN alice

C->S  LOGIN bob                      (second client)
S->C  OK LOGIN bob
S->A  EVT JOIN bob

C->S  LIST
S->C  OK LIST 2 alice:FREE bob:FREE

C->S  MSG bob hello, want a game ?
S->C  OK MSG bob
S->B  EVT MSG alice hello, want a game ?
```

### 8.2 Challenge and first move

```
A->S  CHALLENGE bob
S->A  OK CHALLENGE bob
S->B  EVT CHALLENGE alice

B->S  ACCEPT
S->B  OK ACCEPT 1
S->A  EVT START 1 alice bob bob
S->B  EVT START 1 alice bob bob
S->A  EVT BOARD 1 4 4 4 4 4 4 4 4 4 4 4 4 0 0 bob
S->B  EVT BOARD 1 4 4 4 4 4 4 4 4 4 4 4 4 0 0 bob

A->S  MOVE 3
S->A  ERR 301 not your turn

B->S  MOVE 8
S->B  OK MOVE 8
S->A  EVT BOARD 1 4 4 4 4 4 4 4 0 5 5 5 5 0 0 alice
S->B  EVT BOARD 1 4 4 4 4 4 4 4 0 5 5 5 5 0 0 alice
```

### 8.3 Spectating

```
C->S  GAMES
S->C  OK GAMES 1 1:alice:bob

C->S  WATCH 1
S->C  OK WATCH 1
S->C  EVT BOARD 1 4 4 4 4 4 4 4 0 5 5 5 5 0 0 alice

      ... carol now receives every EVT BOARD of game 1 ...
```

### 8.4 Disconnection mid-game

```
      (bob's socket closes abruptly)
S->A  EVT OVER 1 12 10 ABORT bob
S->C  EVT OVER 1 12 10 ABORT bob      (spectator)
S->A  EVT LEFT bob
```

Alice returns to `LOGGED_IN`, carol stops watching, the server keeps running.

---

## 9. Implementation checklist

- [ ] Verbs compared with `strcasecmp`
- [ ] Input line buffered **per client** until `\n` is found
- [ ] Line longer than 512 bytes -> `ERR 401`, discard up to next `\n`, do not disconnect
- [ ] Every command checks the caller's state before anything else
- [ ] `MSG` and `BIO ADD` take the rest of the line as one argument
- [ ] `|` rejected inside bio lines
- [ ] One single `remove_client()` handling: client table, pending challenges,
      active game, every spectator list
- [ ] Every `OK`/`ERR` goes to exactly one client; every `EVT` to a defined set