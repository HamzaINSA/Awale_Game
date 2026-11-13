# Manuel utilisateur — Awalé en réseau

Ce manuel décrit **toutes les fonctionnalités** du projet et la façon de les utiliser, côté **serveur**
(personne qui héberge les parties) et côté **client** (joueur). Pour compiler et lancer le projet, voir `README.md`.
Pour la spécification technique complète du protocole, voir `protocol.md`.

## Sommaire

1. [Fonctionnalités](#1-fonctionnalités)
2. [Le serveur](#2-le-serveur)
3. [Le client](#3-le-client)
4. [Principes à connaître](#4-principes-à-connaître)
5. [Référence des commandes](#5-référence-des-commandes)
6. [Les événements](#6-les-événements)
7. [Les codes d'erreur](#7-les-codes-derreur)
8. [Les règles du jeu](#8-les-règles-du-jeu)
9. [Exemple de session](#9-exemple-de-session)
10. [Limites connues et choix de confidentialité](#10-limites-connues-et-choix-de-confidentialité)

---

## 1. Fonctionnalités

| Fonctionnalité | Commandes | Résumé |
|---|---|---|
| **Connexion et salon** | `LOGIN`, `LIST`, `WHO`, `QUIT` | se connecter sous un nom, voir qui est en ligne et qui est libre |
| **Défis** | `CHALLENGE`, `ACCEPT`, `REFUSE` | proposer une partie, l'accepter ou la refuser |
| **Parties** | `MOVE` | jouer une case ; plateau envoyé aux deux joueurs après chaque coup ; **plusieurs parties simultanées** |
| **Fin de partie** | (événements) | victoire, égalité, ou abandon si un joueur part ; déconnexion brutale gérée proprement |
| **Messages privés** | `MSG` | écrire à un autre joueur, au salon comme en pleine partie |
| **Bio** | `BIO ADD`, `BIO CLEAR`, `BIO GET` | une courte présentation lisible par les autres |
| **Spectateur** | `GAMES`, `WATCH`, `UNWATCH` | lister les parties en cours et en suivre une |
| **Mode privé et amis** | `PRIVATE`, `FRIEND` | restreindre ses parties à ses amis |
| **Classement Elo** | `RANK`, `RATING` (+ événement `EVT RATING`) | note de chaque joueur, mise à jour à chaque partie |
| **Sauvegarde et rejeu** | (automatique) et `./client --replay` | les parties terminées sont écrites dans un fichier et peuvent être rejouées hors ligne |
| **Client** | `./client` | affiche les événements en temps réel, sans appuyer sur Entrée, et dessine le plateau |

---

## 2. Le serveur

### Lancer et arrêter

```bash
./server [port [dossier_de_sauvegarde]]
```

- `port` : port TCP d'écoute (défaut **9999**).
- `dossier_de_sauvegarde` : dossier où le serveur écrit les parties terminées et le classement (défaut **`saves`**, créé au
  besoin, relatif au dossier où le serveur est lancé).
- Pour l'arrêter : **CTRL-C** (ou `SIGTERM`). Le serveur ferme proprement toutes les connexions et affiche `stopped`.

Le serveur n'a **pas d'interface interactive** : il affiche un journal (log) sur sa sortie standard et on ne lui tape rien.

### Ce qu'il affiche

Quelques lignes préfixées `[server]` : démarrage (port, dossier, nombre de joueurs déjà notés), connexions et
déconnexions, connexion d'un joueur sous son nom, partie sauvegardée (`game 3 saved in saves/…`), partie privée non
sauvegardée, arrêt. **Le contenu des messages privés et des bios n'est jamais écrit dans le journal.**

### Capacités

| Élément | Valeur |
|---|---|
| Clients connectés en même temps | **20** (le 21e reçoit `ERR 501 server full` puis est déconnecté) |
| Parties en même temps | **10** |
| Taille maximale d'une ligne | 512 octets (`ERR 401` au-delà ; le client n'est pas déconnecté) |
| Joueurs notés (Elo) | 100 |

### Fichiers produits

Dans le dossier de sauvegarde :

- `game_<date>-<heure>_<numéro>.txt` : une partie **terminée normalement** (voir [§5.9](#59-sauvegarde-et-rejeu)) ;
- `ratings.txt` : le classement Elo, relu au démarrage suivant.

Si `ratings.txt` est **invalide**, le serveur refuse de démarrer (`cannot start: fix or remove …`) pour ne pas l'écraser :
corrige-le ou supprime-le.

---

## 3. Le client

### Lancer

```bash
./client <adresse_ip> <port>           # se connecter, ex. ./client 127.0.0.1 9777
./client --replay <fichier_de_partie>  # rejouer une partie sauvegardée, hors ligne
```

### Utilisation

- Le client affiche `connected to <ip>:<port>`. Ensuite **tout ce que tu tapes est envoyé au serveur** comme une commande
  (une ligne, validée par Entrée). Les verbes ne sont pas sensibles à la casse (`login alice` = `LOGIN alice`), les noms
  d'utilisateur le sont.
- **Tout ce que le serveur envoie s'affiche aussitôt**, même pendant que tu n'écris rien : réponses (`OK …`, `ERR …`) et
  événements (`EVT …`). C'est le rôle de la double surveillance clavier/socket du client.
- Les lignes `EVT BOARD` sont **dessinées** sous forme de plateau (voir ci-dessous). Les autres lignes sont affichées telles quelles.
- Pour quitter : tape **`QUIT`**, ou **CTRL-D**, ou CTRL-C. Si le serveur s'arrête, le client affiche `server disconnected` et se termine.
- Seul l'**ASCII imprimable** est accepté (pas d'accents) dans les commandes et les textes.

### Le plateau

```
--- partie 1 ---
alice (cases 7 a 12) : 0 points
 12   11   10    9    8    7
[ 4] [ 4] [ 4] [ 4] [ 4] [ 4]
[ 4] [ 4] [ 4] [ 4] [ 4] [ 4]
  1    2    3    4    5    6
bob (cases 1 a 6) : 0 points
Tour de alice (cases 7 a 12)  <-- c'est a vous de jouer
Vous etes alice : vous jouez les cases 7 a 12
```

- Les numéros sous et sur le plateau sont **ceux qu'on tape** dans `MOVE`.
- **Rangée du bas, cases 1 à 6** : le joueur qui a **accepté** le défi. **Rangée du haut, cases 7 à 12** : celui qui a **défié**.
  Le nom de chacun est écrit à côté de son score.
- **`Tour de <nom> (cases X a Y)`** indique qui doit jouer, et `<-- c'est a vous de jouer` apparaît quand c'est toi.
  `Vous etes <nom> : vous jouez les cases …` rappelle quelles cases sont les tiennes. Attention : **le premier joueur est tiré au
  hasard**, donc le défieur peut commencer : il joue alors les cases 7 à 12, pas 1 à 6.
- Un spectateur voit les noms et les cases (il les apprend avec `GAMES` avant `WATCH`) mais pas les lignes « c'est a vous » et « Vous etes ».
- Le client retient ces noms à partir de `OK LOGIN`, `EVT START` et `OK GAMES`.

### Rejeu hors ligne

```bash
./client --replay saves/game_<…>.txt
```

Rejoue la partie coup par coup, **sans serveur** : le plateau est dessiné après chaque coup, **Entrée** passe au suivant. À la
fin : `End of the game: <s1>-<s2>, WIN <nom>` (ou `DRAW`). Le code de sortie est 0 si le fichier est cohérent, 1 sinon (fichier
absent, pas une sauvegarde, coup illégal, score ou vainqueur différents de ceux du fichier).

---

## 4. Principes à connaître

- **États d'un client** : *connecté* (pas encore de nom : seules `LOGIN` et `QUIT` sont acceptées), *dans le salon*
  (`LOGGED_IN`), *en partie* (`IN_GAME`). Une commande hors de son état renvoie `ERR 403`. Les commandes de chaque section
  indiquent les états autorisés.
- **Un message = une ligne.** Une commande reçoit **toujours exactement une réponse** (`OK …` ou `ERR <code> <texte>`).
  Les `EVT …` sont **envoyés sans qu'on les demande** (défi reçu, coup de l'adversaire, message…).
- **Noms d'utilisateur** : 1 à 16 caractères parmi `A-Z a-z 0-9 _ -`. Pas d'espace.
- **Textes libres** (`MSG`, `BIO ADD`) : tout le reste de la ligne, espaces compris, ASCII imprimable.
- **Numérotation des cases** : 1 à 12 dans le protocole.
- **Pas de mot de passe** : un nom est libre dès que son porteur est parti (voir [§10](#10-limites-connues-et-choix-de-confidentialité)).

---

## 5. Référence des commandes

Notation : `<…>` obligatoire, `[…]` facultatif. Chaque réponse de succès commence par `OK`, chaque erreur par `ERR <code>`
(voir [§7](#7-les-codes-derreur)).

### 5.1 Session

| Commande | États | Réponse | Erreurs |
|---|---|---|---|
| `LOGIN <nom>` | connecté | `OK LOGIN <nom>` | 101 nom déjà pris, 102 nom invalide, 403 déjà connecté |
| `QUIT` | tous | `OK BYE`, puis le serveur ferme la connexion | – |
| `WHO` | salon, partie | `OK WHO <ton nom> <état>` (`LOGGED_IN` ou `IN_GAME`) | – |

`QUIT` pendant une partie **abandonne la partie** (voir [§6](#6-les-événements) : `EVT OVER … ABORT`).

### 5.2 Salon

| Commande | États | Réponse | Erreurs |
|---|---|---|---|
| `LIST` | salon, partie | `OK LIST <n> <nom>:<état> …` avec `FREE` (disponible) ou `BUSY` (en partie), toi inclus | – |

Exemple : `OK LIST 3 alice:FREE bob:BUSY hamza:FREE`.

### 5.3 Messages privés

| Commande | États | Réponse | Erreurs |
|---|---|---|---|
| `MSG <nom> <texte>` | salon, partie | `OK MSG <nom>` ; le destinataire reçoit `EVT MSG <expéditeur> <texte>` | 201 destinataire inconnu, 404 texte vide ou invalide (1 à 400 caractères ASCII), 404 aussi si tu t'écris à toi-même |

Le message est **privé** : seul le destinataire le reçoit. Il peut être envoyé pendant une partie.

### 5.4 Bio

Une bio = jusqu'à **10 lignes** de **1 à 40 caractères** ASCII, sans le caractère `|`.

| Commande | États | Réponse | Erreurs |
|---|---|---|---|
| `BIO ADD <texte>` | salon, partie | `OK BIO <n>` (n = nombre de lignes) | 105 bio pleine, 404 ligne vide, trop longue ou contenant `\|` |
| `BIO CLEAR` | salon, partie | `OK BIO 0` | 402 si un argument est ajouté |
| `BIO GET <nom>` | salon, partie | `OK BIO <nom> <n> <ligne1>\|<ligne2>\|…` | 201 joueur inconnu |

La bio est **perdue quand le joueur se déconnecte**. Les 40 caractères par ligne garantissent que `BIO GET` tient toujours
dans une seule ligne de 512 octets.

### 5.5 Défis et parties

| Commande | États | Réponse | Erreurs |
|---|---|---|---|
| `CHALLENGE <nom>` | salon | `OK CHALLENGE <nom>` ; la cible reçoit `EVT CHALLENGE <toi>` | 201 inconnu, 202 tu te défies toi-même, 203 la cible est en partie, 204 tu as déjà un défi en attente, 205 la cible a déjà un défi en attente |
| `ACCEPT` | salon | `OK ACCEPT <id_partie>` ; **les deux joueurs** reçoivent `EVT START` puis `EVT BOARD` | 206 aucun défi en attente |
| `REFUSE` | salon | `OK REFUSE` ; le défieur reçoit `EVT REFUSED <toi>` | 206 aucun défi en attente |
| `MOVE <case>` | partie | `OK MOVE <case>` ; **les deux joueurs** (et les spectateurs) reçoivent `EVT BOARD` | 301 pas ton tour, 302 case hors de 1-12, 303 la case n'est pas à toi, 304 case vide, 305 coup illégal (voir §8), 402 ce n'est pas un nombre |

Déroulement :

1. `alice` : `CHALLENGE bob`.
2. `bob` : `ACCEPT` (ou `REFUSE`). **Celui qui accepte** possède les cases 1 à 6 ; **le défieur** les cases 7 à 12.
3. Le **premier joueur est tiré au hasard** ; `EVT START` et `EVT BOARD` le nomment.
4. Chacun joue à son tour avec `MOVE`. Après chaque coup, le nouveau plateau arrive chez les deux joueurs.
5. La partie se termine (voir §8) : `EVT OVER`, puis les deux joueurs retournent au salon.

Un défi en attente est annulé si l'un des deux joueurs part ou si l'un des deux entre dans une autre partie.
Un joueur ne peut avoir qu'un défi en attente à la fois, et personne ne peut défier un joueur déjà en partie.
**Plusieurs parties peuvent se dérouler en même temps** (10 au maximum), sans interférence.

### 5.6 Spectateur

| Commande | États | Réponse | Erreurs |
|---|---|---|---|
| `GAMES` | salon, partie | `OK GAMES <n> <id>:<joueur1>:<joueur2> …` | – |
| `WATCH <id>` | salon | `OK WATCH <id>` suivi aussitôt du plateau (`EVT BOARD`) | 207 partie inconnue (ou invisible, voir §5.7), 402 id invalide, 403 tu es en partie |
| `UNWATCH` | salon | `OK UNWATCH` | 208 tu ne regardes aucune partie |

Un spectateur reçoit **tous les plateaux** de la partie suivie, puis `EVT OVER` à la fin. Il reste dans le salon : il peut écrire,
être défié, etc. S'il accepte un défi, il cesse de regarder. Un client suit **une seule partie à la fois** (un nouveau `WATCH`
remplace le précédent). Dans `GAMES`, le premier joueur cité est celui qui a accepté.

### 5.7 Mode privé et liste d'amis

Une partie n'est regardable par `X` que si, **pour chacun de ses deux joueurs**, le mode privé est coupé **ou** `X` est dans
la liste d'amis de ce joueur. Une partie interdite est **invisible** : absente de `GAMES`, et `WATCH` répond `207` comme si elle n'existait pas
(rien n'indique qui joue contre qui). Tu vois toujours **ta propre** partie dans `GAMES`.

| Commande | États | Réponse | Erreurs |
|---|---|---|---|
| `PRIVATE ON` / `PRIVATE OFF` | salon, partie | `OK PRIVATE ON` / `OK PRIVATE OFF` | 402 autre argument |
| `PRIVATE` | salon, partie | l'état actuel du mode | – |
| `FRIEND ADD <nom>` | salon, partie | `OK FRIEND <n>` (n = nombre d'amis) | 201 inconnu (il doit être connecté), 404 toi-même, 106 liste pleine (10 amis) |
| `FRIEND DEL <nom>` | salon, partie | `OK FRIEND <n>` | – |
| `FRIEND LIST` | salon, partie | `OK FRIEND <n> <ami1> <ami2> …` | – |

- L'amitié est **à sens unique** : « mes amis peuvent regarder mes parties ».
- `PRIVATE ON` ou `FRIEND DEL` **en pleine partie** retire aussitôt les spectateurs qui n'ont plus le droit : ils reçoivent
  `EVT UNWATCH <id>`.
- **Une partie où l'un des joueurs est en mode privé à la fin n'est pas sauvegardée.**
- Le mode privé et la liste d'amis sont **perdus à la déconnexion**.

### 5.8 Classement Elo

Chaque joueur commence à **1000**. À la fin d'une partie **terminée normalement** (victoire ou égalité), les deux notes sont
recalculées (formule Elo, K = 32 ; une égalité vaut un demi-point ; ce que l'un gagne, l'autre le perd). Entre deux joueurs de même
note, une victoire vaut +16 / −16.

| Commande | États | Réponse | Erreurs |
|---|---|---|---|
| `RANK` | salon, partie | `OK RANK <n> <nom>:<note>:<victoires>:<défaites>:<nuls> …` (les 10 meilleurs) | – |
| `RATING <nom>` | salon, partie | `OK RATING <nom> <note> <victoires> <défaites> <nuls>` | 201 inconnu et jamais classé |

À la fin de chaque partie notée, **chaque joueur** reçoit `EVT RATING <id> <ancienne> <nouvelle>`.
Les parties **abandonnées** ne sont **pas notées**. Les parties privées sont notées normalement. Les notes sont conservées dans
`ratings.txt` et retrouvées au redémarrage du serveur.

### 5.9 Sauvegarde et rejeu

- À la fin d'une partie **terminée normalement**, le serveur écrit `game_<date>-<heure>_<id>.txt` dans le dossier de sauvegarde.
- Le fichier contient : les deux joueurs, qui a commencé, la liste des coups (cases 1 à 12), le score et le résultat.

  ```
  AWALE-SAVE 1
  game 2
  player1 bob          (celui qui a accepté, cases 1-6)
  player2 alice
  first 0              (0 : player1 a commencé)
  moves 5 10 1 9 …
  score 25 6
  result WIN bob
  ```
- **Ne sont pas sauvegardées** : les parties **abandonnées**, les parties **privées**, et les parties de plus de **1000 coups**.
- **Rejeu** : `./client --replay <fichier>` (voir [§3](#rejeu-hors-ligne)). Les coups sont **rejoués avec les règles du jeu**, donc un fichier
  modifié à la main est détecté (`Corrupted save: …`).

---

## 6. Les événements

Lignes envoyées par le serveur **sans requête** (le client les affiche dès leur arrivée).

| Événement | Reçu par | Signification |
|---|---|---|
| `EVT JOIN <nom>` | tous les joueurs connectés | `<nom>` vient de se connecter |
| `EVT LEFT <nom>` | tous les joueurs connectés | `<nom>` est parti |
| `EVT CHALLENGE <nom>` | la cible | `<nom>` te défie (réponds par `ACCEPT` ou `REFUSE`) |
| `EVT REFUSED <nom>` | le défieur | `<nom>` a refusé ton défi |
| `EVT START <id> <joueur1> <joueur2> <premier>` | les deux joueurs | la partie commence ; `<joueur1>` a accepté (cases 1-6) ; `<premier>` joue en premier |
| `EVT BOARD <id> <p1> … <p12> <score1> <score2> <tour>` | les deux joueurs et les spectateurs | état du plateau : 12 cases dans l'ordre 1 à 12, score du joueur 1, score du joueur 2, nom de celui qui doit jouer |
| `EVT OVER <id> <score1> <score2> <résultat>` | les deux joueurs et les spectateurs | fin de partie ; résultat : `WIN <nom>`, `DRAW` ou `ABORT <nom>` (`<nom>` est parti) |
| `EVT MSG <expéditeur> <texte>` | le destinataire | message privé |
| `EVT UNWATCH <id>` | un spectateur | tu ne peux plus regarder cette partie (mode privé, ami retiré) |
| `EVT RATING <id> <ancienne> <nouvelle>` | chaque joueur, après `EVT OVER` | ta note Elo a changé |

Quand un joueur part en pleine partie (`QUIT`, fermeture du terminal, CTRL-C, plantage), l'adversaire et les spectateurs reçoivent
`EVT OVER <id> <s1> <s2> ABORT <nom>`, puis tout le monde reçoit `EVT LEFT <nom>` ; l'adversaire retourne au salon et le serveur
continue normalement.

---

## 7. Les codes d'erreur

Format d'une erreur : `ERR <code> <texte>`.

| Code | Signification |
|---|---|
| 101 | nom d'utilisateur déjà pris |
| 102 | nom d'utilisateur invalide |
| 105 | bio pleine (10 lignes maximum) |
| 106 | liste d'amis pleine (10 maximum) |
| 201 | utilisateur inconnu |
| 202 | tu ne peux pas te défier toi-même |
| 203 | la cible est déjà en partie |
| 204 | tu as déjà un défi en attente |
| 205 | la cible a déjà un défi en attente |
| 206 | aucun défi en attente |
| 207 | partie inconnue (ou invisible pour toi) |
| 208 | tu ne regardes aucune partie |
| 301 | ce n'est pas ton tour |
| 302 | case hors limites (1 à 12) |
| 303 | cette case n'est pas à toi |
| 304 | case vide |
| 305 | coup illégal (voir §8, règle de famine) |
| 401 | ligne trop longue (plus de 512 octets) ; la ligne est ignorée, tu restes connecté |
| 402 | commande mal formée ou verbe inconnu |
| 403 | commande interdite dans ton état actuel |
| 404 | argument invalide (texte vide, trop long, caractère interdit, auto-référence) |
| 501 | serveur plein (20 clients) : la connexion est fermée |

---

## 8. Les règles du jeu

Les règles sont appliquées par le serveur, qui est la seule autorité.

- 12 cases, 4 graines chacune au départ (48 graines). Le joueur qui a accepté possède les cases 1 à 6, l'autre les cases 7 à 12.
- Un coup vide la case choisie et sème ses graines une à une dans les cases suivantes (numéros croissants, 12 est suivie de 1).
  À partir de 12 graines, la case de départ est **sautée**.
- **Capture** : si la dernière graine tombe dans une case de l'adversaire qui contient alors 2 ou 3 graines, ces graines sont
  prises. La capture continue en arrière tant que la case précédente est aussi chez l'adversaire et contient 2 ou 3 graines.
- **Rafle totale** : un coup qui prendrait toute la rangée de l'adversaire est autorisé, mais **ne capture rien**.
- **Famine** : si l'adversaire n'a plus aucune graine, ton coup doit lui en donner ; sinon il est refusé (`ERR 305`).
- **Fin de partie** : un joueur qui atteint **25 points** gagne aussitôt. La partie s'arrête aussi quand le joueur qui doit jouer
  n'a aucun coup possible, ou quand il reste **3 graines ou moins** sur le plateau : chacun garde alors les graines de son côté, le
  meilleur score gagne (égalité : `DRAW`).
- Il n'y a **pas de règle de répétition** : une partie peut théoriquement tourner sans fin avec quelques graines (voir §10).

---

## 9. Exemple de session

`alice` et `bob` (deux terminaux), serveur sur le port 9777. Les lignes `>` sont tapées, les autres affichées par le client.

```
alice> LOGIN alice
OK LOGIN alice
bob>   LOGIN bob
OK LOGIN bob
(alice voit apparaître :) EVT JOIN bob

alice> MSG bob salut on joue ?
OK MSG bob
(bob voit :) EVT MSG alice salut on joue ?

alice> CHALLENGE bob
OK CHALLENGE bob
(bob voit :) EVT CHALLENGE alice
bob>   ACCEPT
OK ACCEPT 1
(les deux voient :) EVT START 1 bob alice bob
                    puis le plateau dessiné, "Tour de bob"

bob>   MOVE 3
OK MOVE 3
(les deux voient le nouveau plateau, "Tour de alice")
alice> MOVE 3
ERR 303 this pit is not yours          (la case 3 est à bob)
alice> MOVE 9
OK MOVE 9
...
(à la fin, les deux voient :) EVT OVER 1 12 26 WIN alice
                              EVT RATING 1 1000 984       (chez bob)
alice> RANK
OK RANK 2 alice:1016:1:0:0 bob:984:0:1:0
```

Un troisième joueur `carol` peut suivre la partie avec `GAMES` (`OK GAMES 1 1:bob:alice`) puis `WATCH 1`.

---

## 10. Limites connues et choix de confidentialité

- **Pas d'authentification.** Un nom d'utilisateur n'est pas une identité : quand `bob` est parti, quelqu'un d'autre peut se
  connecter sous le nom `bob` et profiter de sa place dans une liste d'amis, ou de sa note Elo. Quelqu'un peut aussi créer
  plusieurs noms pour fausser le classement.
- **Données conservées sur le disque du serveur** : les noms des joueurs, la liste des coups, le score et le résultat des parties
  terminées non privées, et le classement Elo. Elles ne sont pas effacées automatiquement et les joueurs ne sont pas prévenus pendant la
  partie. Le mode privé évite la sauvegarde d'une partie. **Les messages privés et les bios ne sont jamais écrits** (ni fichier, ni journal).
- **Parties publiques par défaut** : tout joueur connecté peut regarder n'importe quelle partie, sauf si l'un des joueurs a activé
  le mode privé.
- **Parties infinies possibles** : le moteur n'a pas de règle de répétition (quelques graines peuvent tourner indéfiniment). Une
  partie de plus de 1000 coups n'est pas sauvegardée.
- **Abandons non notés** : on peut quitter pour éviter une défaite sans perdre de points Elo.
- **En mémoire seulement** : bios, listes d'amis, mode privé, défis en attente et parties en cours disparaissent quand le joueur se
  déconnecte ou quand le serveur s'arrête. Seuls les fichiers de parties terminées et `ratings.txt` survivent.
- **Pas de limite de débit** : un client peut envoyer beaucoup de `MSG`.
- **ASCII seulement** : les accents sont refusés dans les noms, messages et bios.
- **Capacité** : 20 clients, 10 parties, 100 joueurs notés.
- **Commande `SHOW`** (redemander le plateau), décrite dans `protocol.md`, n'est **pas implémentée**.
