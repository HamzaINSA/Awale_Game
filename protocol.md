# PROTOCOLE — Serveur de jeu d'Awalé

Version 1.0. Protocole client/serveur en texte, orienté lignes, au-dessus de TCP.

Ce document est le contrat entre `client.c` et `server.c` : les deux sont écrits d'après lui. C'est aussi la
référence qui permet de tester le serveur avec `nc` avant même qu'un client existe.

> **Convention de langue.** Le protocole lui-même reste en anglais : les verbes (`LOGIN`, `MOVE`…), les mots-clés
> (`OK`, `ERR`, `EVT`, `FREE`, `BUSY`…) et le texte des erreurs sont envoyés tels quels par le serveur. Ce document
> les cite sans les traduire et en donne le sens en français.

---

## 1. Règles de transport

| Règle | Valeur |
|-------|--------|
| Transport | TCP (`SOCK_STREAM`) |
| Port par défaut | 9999 |
| Un message = | une ligne terminée par `\n` (LF) |
| `\r` final | toléré en entrée et supprimé ; jamais envoyé |
| Encodage | ASCII imprimable uniquement (0x20–0x7E) + le `\n` final |
| Longueur maximale d'une ligne | **512 octets**, `\n` compris |
| Verbes | insensibles à la casse (`LOGIN` = `login`) |
| Noms d'utilisateur | sensibles à la casse |
| Ligne vide | ignorée, aucune réponse |

Une ligne de plus de 512 octets est une erreur : le serveur répond `ERR 401` et ignore ce qui suit jusqu'au prochain
`\n`. Il ne déconnecte **pas** le client.

> **Pourquoi un découpage par `\n`.** TCP est un flux d'octets sans frontières de messages (un `send` ne correspond pas
> à un `recv`). Le protocole applicatif doit donc délimiter lui-même ses messages. Un délimiteur `\n` est préféré à un
> préfixe de longueur parce que toutes les données sont du texte, et parce qu'il permet de tester tout le serveur avec
> `nc` dès le premier jour.

---

## 2. Grammaire des messages

```
<VERBE> [<arg1>] [<arg2>] [<texte libre>]
```

- Les arguments sont séparés par **un ou plusieurs espaces**.
- Seules les commandes `MSG` et `BIO ADD` acceptent une **fin de ligne en texte libre** : tout ce qui suit leurs
  arguments fixes forme un seul argument, espaces compris.
- Toutes les autres commandes découpent la ligne sur les espaces. Un argument en trop est une erreur (`ERR 402`).

### Règles des noms d'utilisateur

- 1 à 16 caractères
- autorisés : `A-Z`, `a-z`, `0-9`, `_`, `-`
- **pas d'espace** (c'est ce qui garde l'analyse très simple)

### Règles du texte libre

- 1 à 400 caractères
- ASCII imprimable uniquement

---

## 3. Les trois familles de messages

| Famille | Sens | Préfixe | Déclenchée par |
|---------|------|---------|----------------|
| **Requête** | client → serveur | un verbe | l'utilisateur qui tape une commande |
| **Réponse** | serveur → client | `OK` ou `ERR` | répond à la requête qui vient d'être envoyée |
| **Événement** | serveur → client | `EVT` | **rien de ce que le client a demandé** : un défi reçu, le coup de l'adversaire, un message |

**Cette distinction est la raison pour laquelle le client doit surveiller plusieurs sources à la fois.** Le client ne
peut pas se contenter d'un `write` suivi d'un `read` : un événement peut arriver à tout moment, y compris pendant que
l'utilisateur tape. Le client exécute donc `select()` sur `stdin` et sur la socket.

Règles :
- Une requête produit **exactement une** ligne `OK` ou `ERR` pour son expéditeur.
- Les événements sont indépendants et peuvent arriver à tout moment, pour n'importe quel client.
- Une ligne `EVT` n'est jamais la réponse à quoi que ce soit.

---

## 4. États d'un client

```
                 LOGIN
   CONNECTED ──────────────► LOGGED_IN ◄─────────────┐
       │                      │     ▲                │
       │                CHALLENGE    │ fin de partie  │
       │                      ▼      │                │
       │              (défi en attente)              │
       │                      │                      │
       │                   ACCEPT                    │
       │                      ▼                      │
       │                   IN_GAME ──────────────────┘
       │
       └── QUIT / déconnexion ──► (supprimé)
```

- `CONNECTED` : socket ouverte, pas encore de nom. Seules `LOGIN` et `QUIT` sont acceptées.
- `LOGGED_IN` : dans le salon. Peut défier, écrire, regarder une partie, lire les bios.
- `IN_GAME` : en train de jouer. Peut encore écrire et lire les bios, mais **ne peut pas** défier ni regarder une partie.

Un défi en attente est un **indicateur**, pas un état : le défieur reste `LOGGED_IN`.
Regarder une partie est un **champ** (`watching = game_id`), pas un état : un spectateur reste `LOGGED_IN` et peut
être défié.

Toute commande émise depuis un mauvais état renvoie `ERR 403`.

---

## 5. Commandes

Dans les blocs de description : `Request` = requête, `State` = états autorisés, `Success` = réponse en cas de succès,
`Errors` = erreurs possibles, `Effect` = effet, `Event` = événement envoyé.

### 5.1 Session

#### LOGIN

```
  Request : LOGIN <username>
  State   : CONNECTED
  Success : OK LOGIN <username>
  Errors  : 101 username already taken          (nom déjà pris)
            102 invalid username                (nom invalide)
            403 already logged in               (déjà connecté)
  Effect  : CONNECTED -> LOGGED_IN
  Event   : EVT JOIN <username>   envoyé à tous les autres clients connectés
```

#### QUIT

```
  Request : QUIT
  State   : tous
  Success : OK BYE
  Effect  : le serveur ferme la connexion après avoir envoyé la réponse.
            Si le client était en partie, la partie est abandonnée (voir 5.4 et 8.4).
  Event   : EVT LEFT <username>   envoyé à tous les autres clients connectés
```

#### WHO

```
  Request : WHO
  State   : LOGGED_IN, IN_GAME
  Success : OK WHO <username> <state>
  Purpose : débogage. Renvoie le nom et l'état de celui qui interroge.
```

### 5.2 Salon

#### LIST

```
  Request : LIST
  State   : LOGGED_IN, IN_GAME
  Success : OK LIST <n> <user1>:<state1> <user2>:<state2> ...
  Note    : <n> est le nombre d'entrées. <state> vaut FREE (disponible) ou BUSY (en partie).
            Celui qui interroge figure dans la liste.
  Example : OK LIST 3 alice:FREE bob:BUSY hamza:FREE
```

#### MSG

```
  Request : MSG <username> <text>
  State   : LOGGED_IN, IN_GAME
  Success : OK MSG <username>
  Errors  : 201 no such user                    (destinataire inconnu)
            404 invalid argument                (message vide, texte invalide — pas 1 à 400 caractères
                                                 ASCII imprimables —, ou message à soi-même)
  Event   : EVT MSG <from> <text>   envoyé au destinataire
  Note    : <text> est la fin de ligne en texte libre, espaces compris.
            Fonctionne au salon et pendant une partie. Le destinataire connaît toujours
            l'expéditeur grâce au champ <from> : il n'y a rien à désambiguïser.
```

#### BIO

```
  Request : BIO ADD <text>
  State   : LOGGED_IN, IN_GAME
  Success : OK BIO <n>            <n> = nombre de lignes maintenant enregistrées
  Errors  : 105 bio is full       (bio pleine, 10 lignes au maximum)
            404 invalid argument  (ligne vide, trop longue ou contenant « | »)
  Effect  : ajoute une ligne à la bio de celui qui écrit

  Request : BIO CLEAR
  Success : OK BIO 0
  Effect  : efface la bio de celui qui écrit

  Request : BIO GET <username>
  Success : OK BIO <username> <n> <line1>|<line2>|...
  Errors  : 201 no such user
  Note    : les lignes sont jointes par le caractère « | », qui est donc interdit
            dans une ligne de bio (refusé avec ERR 404).
            Une ligne de bio fait de 1 à 40 caractères ASCII imprimables (et non 400 comme MSG) :
            10 lignes de 40 caractères, plus les séparateurs et le début de la réponse,
            restent sous la limite de 512 octets, donc BIO GET tient toujours sur UNE seule ligne.
```

> **Pourquoi `BIO ADD` ligne par ligne.** Un mode de saisie sur plusieurs lignes obligerait le serveur à abandonner le
> modèle « une commande par ligne » et à suivre un sous-état par client. Ajouter une ligne par commande garde un
> analyseur uniforme et ne coûte rien à l'utilisateur.

### 5.3 Mise en relation

#### CHALLENGE

```
  Request : CHALLENGE <username>
  State   : LOGGED_IN, sans défi en attente
  Success : OK CHALLENGE <username>
  Errors  : 201 no such user
            202 cannot challenge yourself                (on ne peut pas se défier soi-même)
            203 target is already in a game              (la cible est déjà en partie)
            204 you already have a pending challenge     (vous avez déjà un défi en attente)
            205 target already has a pending challenge   (la cible a déjà un défi en attente)
  Effect  : enregistre un défi en attente du joueur vers la cible
  Event   : EVT CHALLENGE <from>   envoyé à la cible
```

Un défi en attente est annulé si l'un des deux joueurs se déconnecte, ou s'il entre dans une autre partie.

#### ACCEPT / REFUSE

```
  Request : ACCEPT
  State   : LOGGED_IN, un défi est en attente pour celui qui écrit
  Success : OK ACCEPT <game_id>
  Errors  : 206 no pending challenge            (aucun défi en attente)
  Effect  : les deux joueurs passent IN_GAME, une partie est créée,
            le serveur tire au hasard le premier joueur
  Events  : EVT START <game_id> <player1> <player2> <first_player>
              envoyé aux deux joueurs. player1 est celui qui a ACCEPTÉ (cases 1 à 6),
              player2 est le défieur (cases 7 à 12).
            EVT BOARD ...   (voir 5.4) envoyé aux deux joueurs

  Request : REFUSE
  Success : OK REFUSE
  Errors  : 206 no pending challenge
  Event   : EVT REFUSED <username>   envoyé au défieur
```

#### GAMES / WATCH / UNWATCH

```
  Request : GAMES
  State   : LOGGED_IN, IN_GAME
  Success : OK GAMES <n> <id1>:<p1>:<p2> <id2>:<p3>:<p4> ...
  Example : OK GAMES 2 1:alice:bob 2:carol:dave      (le premier nom est celui qui a accepté)

  Request : WATCH <game_id>
  State   : LOGGED_IN (un joueur en partie ne peut pas regarder une autre partie)
  Success : OK WATCH <game_id>
  Errors  : 207 no such game                    (partie inconnue)
            402 malformed command               (l'identifiant n'est pas un nombre)
            403 command not allowed in your current state   (vous êtes en partie)
  Effect  : celui qui écrit est ajouté aux spectateurs de la partie
  Event   : EVT BOARD ...   envoyé immédiatement au nouveau spectateur

  Request : UNWATCH
  State   : LOGGED_IN
  Success : OK UNWATCH
  Errors  : 208 not watching any game           (vous ne regardez aucune partie)
```

Un client regarde au plus une partie à la fois. Un `WATCH` pendant qu'il en regarde déjà une remplace la précédente.

Une partie que celui qui interroge n'a pas le droit de regarder (voir PRIVATE plus bas) est **invisible** : elle est absente
de `GAMES`, et `WATCH` répond `207` comme si elle n'existait pas, afin que rien ne fuite sur qui joue contre qui. Un
joueur voit toujours sa propre partie dans `GAMES`.

#### PRIVATE / FRIEND

```
  Request : PRIVATE [ON|OFF]
  State   : LOGGED_IN, IN_GAME
  Success : OK PRIVATE ON | OK PRIVATE OFF      (PRIVATE seul indique seulement le mode)
  Errors  : 402 malformed command               (autre chose que ON / OFF)
  Effect  : tant que le mode est ON, mes parties ne peuvent être regardées que par les gens de ma liste d'amis

  Request : FRIEND ADD <username>
  State   : LOGGED_IN, IN_GAME
  Success : OK FRIEND <n>              <n> = nombre d'amis maintenant (ajouter deux fois est sans effet)
  Errors  : 201 no such user           (l'utilisateur doit être connecté)
            404 invalid argument       (on ne peut pas s'ajouter soi-même)
            106 friend list is full    (liste pleine, 10 amis au maximum)

  Request : FRIEND DEL <username>
  Success : OK FRIEND <n>              (retirer quelqu'un qui n'est pas ami est sans effet)

  Request : FRIEND LIST
  Success : OK FRIEND <n> <name1> <name2> ...

  Event   : EVT UNWATCH <game_id>      envoyé à un spectateur qui n'a plus le droit de regarder la partie
```

La règle : une partie ne peut être regardée par X que si, **pour chacun de ses deux joueurs**, le mode privé est OFF ou
X figure dans la liste d'amis de ce joueur. La liste d'amis est **à sens unique** (« mes amis peuvent regarder mes
parties ») et ne dit rien de ce que l'ami autorise lui-même.

`PRIVATE ON` ou `FRIEND DEL` pendant une partie retire aussitôt les spectateurs qui ont perdu le droit
(`EVT UNWATCH <game_id>`, ils ne regardent plus rien). Une partie dont l'un des joueurs est en mode privé **quand elle
se termine n'est pas sauvegardée** sur le serveur (voir `MANUAL.md`, §5.9).

Les listes d'amis et le mode privé sont gardés en mémoire et perdus quand l'utilisateur se déconnecte. Un nom
d'utilisateur n'est pas une identité (il n'y a pas de mot de passe) : une fois que `bob` est parti, n'importe qui peut se
connecter sous le nom `bob` et hériter de sa place dans une liste d'amis.

#### RANK / RATING (Elo)

```
  Request : RANK
  State   : LOGGED_IN, IN_GAME
  Success : OK RANK <n> <name>:<rating>:<wins>:<losses>:<draws> ...    les 10 meilleurs, le meilleur d'abord
  Example : OK RANK 2 alice:1016:1:0:0 bob:984:0:1:0

  Request : RATING <username>
  State   : LOGGED_IN, IN_GAME
  Success : OK RATING <username> <rating> <wins> <losses> <draws>
  Errors  : 201 no such user           (l'utilisateur n'a jamais joué de partie notée et n'est pas connecté)

  Event   : EVT RATING <game_id> <old> <new>   envoyé à CHAQUE joueur après EVT OVER
            (sa propre ancienne et nouvelle note)
```

Chaque joueur commence à 1000. Après une partie terminée normalement (victoire ou égalité), les deux notes sont
recalculées avec la formule Elo (K = 32 ; une égalité vaut un demi-point) ; ce que l'un gagne, l'autre le perd. Une
partie terminée par `ABORT` n'est **pas notée**. Les notes sont conservées par le serveur dans
`<dossier_de_sauvegarde>/ratings.txt` et survivent à un redémarrage. Un joueur connecté qui n'a jamais joué a 1000.

### 5.4 Jouer

#### MOVE

```
  Request : MOVE <pit>
  State   : IN_GAME, et c'est le tour de celui qui écrit
  Success : OK MOVE <pit>
  Errors  : 301 not your turn                   (ce n'est pas votre tour)
            302 pit out of range (1-12)         (case hors de 1 à 12)
            303 this pit is not yours           (cette case n'est pas à vous)
            304 pit is empty                    (case vide)
            305 illegal move (would starve the opponent)   (coup illégal : règle de famine)
            402 malformed command               (<pit> n'est pas un nombre)
            403 command not allowed in your current state  (vous n'êtes pas en partie)
  Events  : EVT BOARD ...     envoyé aux deux joueurs et à tous les spectateurs
            EVT OVER ...      si le coup termine la partie
```

Les cases sont numérotées **de 1 à 12 de façon absolue**, dans le sens inverse des aiguilles d'une montre :

```
        joueur2 (cases 7-12)
     12   11   10    9    8    7
   +----+----+----+----+----+----+
   |    |    |    |    |    |    |
   +----+----+----+----+----+----+
   |    |    |    |    |    |    |
   +----+----+----+----+----+----+
      1    2    3    4    5    6
        joueur1 (cases 1-6)
```

Le semis suit `1 → 2 → ... → 12 → 1 → ...`.

> **Pourquoi une numérotation absolue.** Une numérotation relative (chaque joueur voit 1 à 6) imposerait une traduction à
> chaque message, dans les deux sens, et rendrait l'affichage du spectateur ambigu. Avec une numérotation absolue, le
> serveur ne traduit jamais rien.

#### Événement BOARD

```
  EVT BOARD <game_id> <p1> <p2> ... <p12> <score1> <score2> <turn_username>
  Example : EVT BOARD 1 4 4 0 5 5 5 5 4 4 4 4 4 0 0 alice
```

`<p1>` à `<p12>` sont les graines de chaque case, `<score1>` est le score du joueur 1 (celui qui a accepté), `<score2>`
celui du joueur 2, `<turn_username>` le nom de celui qui doit jouer.

**Le plateau est une ligne de nombres. Son affichage est l'affaire du client.** Cela préserve l'invariant « un message =
une ligne » et garde tout le code d'affichage hors du serveur.

#### Événement GAME OVER

```
  EVT OVER <game_id> <score1> <score2> <result>
  <result> : WIN <username> | DRAW | ABORT <username>
  Example  : EVT OVER 1 25 23 WIN alice
             EVT OVER 1 12 10 ABORT bob       (bob s'est déconnecté)
```

Envoyé aux deux joueurs et à tous les spectateurs. Les deux joueurs retournent à `LOGGED_IN`, les spectateurs cessent
de regarder.

#### SHOW (non implémentée)

```
  Request : SHOW
  State   : IN_GAME, ou en train de regarder une partie
  Success : OK SHOW, immédiatement suivi d'une ligne EVT BOARD
  Errors  : 403 vous ne jouez ni ne regardez aucune partie
  Purpose : redemander le plateau après une reconnexion ou un effacement de l'écran
```

Cette commande est spécifiée mais **n'est pas implémentée** dans cette version : le serveur répond `ERR 402` (verbe
inconnu).

---

## 6. Codes d'erreur

Le texte qui suit le code est envoyé **en anglais** par le serveur ; la colonne de droite en donne le sens.

| Code | Texte envoyé par le serveur | Signification |
|------|-----------------------------|---------------|
| **1xx** | | **session** |
| 101 | username already taken | nom d'utilisateur déjà pris |
| 102 | invalid username | nom d'utilisateur invalide |
| 105 | bio is full | bio pleine (10 lignes) |
| 106 | friend list is full | liste d'amis pleine (10 amis) |
| **2xx** | | **salon et mise en relation** |
| 201 | no such user | utilisateur inconnu |
| 202 | cannot challenge yourself | on ne peut pas se défier soi-même |
| 203 | target is already in a game | la cible est déjà en partie |
| 204 | you already have a pending challenge | vous avez déjà un défi en attente |
| 205 | target already has a pending challenge | la cible a déjà un défi en attente |
| 206 | no pending challenge | aucun défi en attente |
| 207 | no such game | partie inconnue (ou invisible pour vous) |
| 208 | not watching any game | vous ne regardez aucune partie |
| **3xx** | | **jeu** |
| 301 | not your turn | ce n'est pas votre tour |
| 302 | pit out of range (1-12) | case hors de 1 à 12 |
| 303 | this pit is not yours | cette case n'est pas à vous |
| 304 | pit is empty | case vide |
| 305 | illegal move (would starve the opponent) | coup illégal : règle de famine |
| **4xx** | | **syntaxe et état** |
| 401 | line too long | ligne trop longue |
| 402 | malformed command | commande mal formée ou verbe inconnu |
| 403 | command not allowed in your current state | commande interdite dans l'état actuel |
| 404 | invalid argument | argument invalide |
| **5xx** | | **serveur** |
| 501 | server full | serveur plein (la connexion est fermée) |

Format : `ERR <code> <message lisible>`. Le client peut se brancher sur le code ; le message est destiné à l'utilisateur
et peut changer sans rien casser.

---

## 7. Règles du jeu appliquées par le serveur

Le serveur est la seule autorité. Le client ne valide jamais un coup. Les règles sont celles de `awale.c` :

- 12 cases (numérotées de 1 à 12 dans le protocole), 4 graines chacune au départ (48 graines en tout).
  Le joueur 1 (celui qui a accepté le défi) possède les cases 1 à 6, le joueur 2 les cases 7 à 12.
- Un coup vide une case et sème ses graines une à une dans les cases suivantes (numéros croissants, 12 est suivie de 1).
  À partir de 12 graines, la **case de départ est sautée**.
- **Capture** : si la dernière graine tombe dans une case de l'adversaire qui contient alors 2 ou 3 graines, ces graines
  sont prises ; la capture continue en arrière tant que la case précédente appartient aussi à l'adversaire et contient 2
  ou 3 graines.
- **Rafle totale** : un coup qui capturerait toute la rangée de l'adversaire est autorisé, mais ne capture rien.
- **Règle de famine** : quand l'adversaire n'a plus aucune graine, le coup doit lui en donner ; un coup qui ne le fait pas
  est illégal (`ERR 305`).
- **Fin de partie** : un joueur qui atteint **25 points** gagne aussitôt. La partie s'arrête aussi quand le joueur qui doit
  jouer n'a aucun coup possible, ou quand il reste 3 graines ou moins sur le plateau : chaque joueur garde alors les
  graines de son côté, et le meilleur score gagne (scores égaux : égalité).
- Les règles n'ont pas de règle de répétition : une partie peut durer indéfiniment avec quelques graines qui tournent
  (le serveur ne sauvegarde une partie que si elle se termine en 1000 coups ou moins).

---

## 8. Exemples de sessions

Notation : `C->S` = client vers serveur, `S->C` = serveur vers ce client, `S->A` = serveur vers le client A (alice),
`S->B` = vers le client B (bob).

### 8.1 Connexion et salon

```
C->S  LOGIN alice
S->C  OK LOGIN alice

C->S  LOGIN bob                      (deuxième client)
S->C  OK LOGIN bob
S->A  EVT JOIN bob

C->S  LIST
S->C  OK LIST 2 alice:FREE bob:FREE

C->S  MSG bob hello, want a game ?
S->C  OK MSG bob
S->B  EVT MSG alice hello, want a game ?
```

### 8.2 Défi et premier coup

alice défie bob, et bob accepte : **bob est donc le joueur 1** (cases 1 à 6) et alice le joueur 2 (cases 7 à 12).

```
A->S  CHALLENGE bob
S->A  OK CHALLENGE bob
S->B  EVT CHALLENGE alice

B->S  ACCEPT
S->B  OK ACCEPT 1
S->A  EVT START 1 bob alice bob
S->B  EVT START 1 bob alice bob
S->A  EVT BOARD 1 4 4 4 4 4 4 4 4 4 4 4 4 0 0 bob
S->B  EVT BOARD 1 4 4 4 4 4 4 4 4 4 4 4 4 0 0 bob

A->S  MOVE 9
S->A  ERR 301 not your turn

B->S  MOVE 3
S->B  OK MOVE 3
S->A  EVT BOARD 1 4 4 0 5 5 5 5 4 4 4 4 4 0 0 alice
S->B  EVT BOARD 1 4 4 0 5 5 5 5 4 4 4 4 4 0 0 alice
```

### 8.3 Spectateur

```
C->S  GAMES
S->C  OK GAMES 1 1:bob:alice

C->S  WATCH 1
S->C  OK WATCH 1
S->C  EVT BOARD 1 4 4 0 5 5 5 5 4 4 4 4 4 0 0 alice

      ... carol reçoit maintenant chaque EVT BOARD de la partie 1 ...
```

### 8.4 Déconnexion en pleine partie

```
      (la socket de bob se ferme brutalement)
S->A  EVT OVER 1 12 10 ABORT bob
S->C  EVT OVER 1 12 10 ABORT bob      (spectateur)
S->A  EVT LEFT bob
```

alice retourne à `LOGGED_IN`, carol cesse de regarder, le serveur continue de fonctionner. Une partie abandonnée n'est ni
sauvegardée ni notée.

---

## 9. Liste de contrôle d'implémentation

Tous ces points sont réalisés et couverts par les tests (`test_srv.py`, tests unitaires).

- [x] Verbes comparés avec `strcasecmp`
- [x] Ligne d'entrée mise en tampon **par client** jusqu'à ce qu'un `\n` soit trouvé
- [x] Ligne de plus de 512 octets → `ERR 401`, on ignore jusqu'au prochain `\n`, on ne déconnecte pas
- [x] Chaque commande vérifie l'état de celui qui écrit avant toute autre chose
- [x] `MSG` et `BIO ADD` prennent la fin de la ligne comme un seul argument
- [x] `|` refusé dans les lignes de bio
- [x] Un seul endroit où un client disparaît (`client_release`, appelé après la boucle) : table des clients,
      défis en attente, partie en cours, spectateurs
- [x] Chaque `OK`/`ERR` va à exactement un client ; chaque `EVT` à un ensemble défini
