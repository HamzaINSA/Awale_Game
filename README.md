# Awalé en réseau — compilation et lancement

TP 2/3/4 de programmation réseaux (INSA Lyon, 4IF). Un **serveur** de jeu d'Awalé en C (TCP, plusieurs
parties simultanées) et un **client** en terminal.

Deux documents accompagnent le code :

| Document | Contenu |
|---|---|
| **`README.md`** (ce fichier) | comment compiler et lancer le projet, organisation du code |
| **`MANUAL.md`** | manuel utilisateur : toutes les fonctionnalités, côté serveur et côté client |
| `protocol.md` | spécification complète du protocole (référence technique) |

## 1. Prérequis

- un système POSIX : développé et testé sous **macOS** (compilateur `clang` appelé par `gcc`) ; le code
  n'utilise que des appels POSIX standard ;
- un compilateur C (`gcc` ou `clang`) et `make` ;
- **Python 3** uniquement pour le test de bout en bout `test_srv.py` (pas nécessaire pour compiler ni jouer).

Aucune bibliothèque externe : seule la bibliothèque mathématique standard est liée (`-lm`, pour le calcul Elo).

## 2. Compilation

Depuis le dossier du projet :

```bash
make            # construit les deux programmes : ./server et ./client
```

Options utiles :

| Commande | Effet |
|---|---|
| `make` ou `make all` | compile `server` et `client` (options `-Wall -Wextra -g`, aucun warning attendu) |
| `make clean` | supprime les fichiers objets (`*.o`, `*.d`) |
| `make fclean` | `clean` + supprime les exécutables |
| `make re` | `fclean` puis `all` |
| `make test` | compile et lance les tests unitaires |

## 3. Lancement

### Serveur

```bash
./server [port [dossier_de_sauvegarde]]
```

| Argument | Défaut | Rôle |
|---|---|---|
| `port` | `9999` | port TCP d'écoute |
| `dossier_de_sauvegarde` | `saves` | dossier des parties terminées et du classement Elo (créé si besoin) |

Exemples : `./server` (port 9999), `./server 9777`, `./server 9777 mes_parties`. Arrêt : **CTRL-C**.

### Client

```bash
./client <adresse_ip> <port>          # jouer
./client --replay <fichier_de_partie> # rejouer hors ligne une partie sauvegardée (sans serveur)
```

Exemple en local, dans deux terminaux :

```bash
./server 9777
./client 127.0.0.1 9777
```

Dans le client, taper `LOGIN alice` puis les commandes décrites dans `MANUAL.md`.
Plusieurs clients peuvent se connecter ensemble (20 au maximum) ; il suffit de lancer `./client` dans
d'autres terminaux, sur la même machine ou depuis une autre machine avec l'adresse IP du serveur.
Le protocole étant du texte, `nc 127.0.0.1 9777` peut remplacer le client pour jouer.

## 4. Démarrage rapide (2 minutes)

1. Terminal 1 : `./server 9777`
2. Terminal 2 : `./client 127.0.0.1 9777`, puis `LOGIN alice`
3. Terminal 3 : `./client 127.0.0.1 9777`, puis `LOGIN bob` (alice voit `EVT JOIN bob` apparaître seul)
4. alice : `CHALLENGE bob` ; bob : `ACCEPT` : le plateau s'affiche chez les deux
5. celui dont c'est le tour joue `MOVE <case>` (bob : cases 1 à 6, alice : cases 7 à 12)

## 5. Tests

```bash
make test                        # tests unitaires : réseau (tampon de lignes), protocole, tables, sauvegarde, Elo
python3 test_srv.py ./server 9900   # test de bout en bout (~1 minute) : lance lui-même le serveur sur le port 9900
```

`test_srv.py` ouvre de vraies connexions TCP et déroule tous les scénarios : connexion, défis, parties
simultanées, déconnexions brutales, messages, bios, spectateurs, mode privé, sauvegarde et rejeu, classement
Elo, redémarrage du serveur. Il affiche `ALL TESTS PASS` si tout est correct.

## 6. Organisation du code

Chaque module a un rôle unique et ne connaît que ceux qui lui sont inférieurs :

| Fichiers | Rôle |
|---|---|
| `awale.c/.h` | **règles du jeu pures** : plateau, légalité des coups, semis, captures, fin de partie. Aucun réseau. |
| `net.c/.h` | **réseau** : création des sockets, envoi d'une ligne, découpage du flux TCP en lignes (`line_buf_t`). Ne connaît ni le jeu ni les commandes. |
| `protocol.c/.h` | **protocole** : fonctions **pures** (aucune E/S) qui découpent une ligne en mots, valident les noms et textes, fabriquent les réponses (`format_board`, `format_over`…). |
| `client_mgr.c/.h` | table des **clients connectés** (20 emplacements fixes) : état, nom, défis en attente, bio, amis, partie suivie. |
| `game_mgr.c/.h` | table des **parties en cours** (10 emplacements fixes) : joueurs, coups joués. |
| `save.c/.h` | **sauvegarde** d'une partie terminée dans un fichier texte, lecture stricte et **rejeu**. |
| `elo.c/.h` | **classement Elo** : formule, table des joueurs notés, fichier `ratings.txt`. |
| `server.c` | boucle `select()`, table des commandes, une fonction `cmd_xxx` par commande. |
| `client.c` | boucle `select()` sur le clavier et la socket, affichage du plateau, mode `--replay`. |

### Choix techniques

- **Un seul processus, une boucle `select()`** : pas de threads, donc pas de verrous ni de courses entre
  clients. Suffisant pour 20 clients. Un client qui part est seulement **marqué** « mort » pendant la boucle et
  retiré après, pour ne jamais modifier la table qu'on est en train de parcourir.
- **Protocole texte, une ligne par message** (`\n`). TCP est un flux d'octets sans frontières de messages :
  un tampon par client découpe sur `\n` (une lecture peut apporter plusieurs lignes ou une demi-ligne). Le texte
  permet de tout tester avec `nc` et de déboguer en lisant les lignes.
- **Trois familles de messages** : requêtes (client → serveur), réponses `OK`/`ERR` (une par requête) et
  événements `EVT` (envoyés sans qu'on les demande). C'est pour recevoir les événements en temps réel que le
  client écoute le clavier **et** la socket.
- **Le serveur est la seule autorité** : toutes les règles sont vérifiées côté serveur (`awale.c`) ; le client
  n'envoie qu'un numéro de case.
- **Tables de taille fixe, pas de `malloc`** : 20 clients, 10 parties, 100 joueurs notés. Pas de fuite mémoire
  possible, comportement prévisible quand c'est plein (`ERR 501 server full`).
- **Fonctions pures** (`protocol.c`, `elo.c`, `save.c`) : testables sans réseau ; elles sont couvertes par des
  tests unitaires, le reste par `test_srv.py`.
- **Vérification avant action** : chaque commande est contrôlée dans l'ordre état du client, arguments, puis
  règles du jeu, avec un code d'erreur précis (`protocol.md` ).
- **Écritures sûres** : le classement est écrit dans un fichier temporaire puis renommé ; un fichier de
  classement invalide empêche le serveur de démarrer au lieu d'être écrasé.
