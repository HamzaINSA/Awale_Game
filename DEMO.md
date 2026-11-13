# Fiche de démo : parcours de toutes les fonctionnalités (10 minutes)

Serveur Awalé en C, protocole texte sur TCP. Tout se passe dans des terminaux : 1 serveur, 4 clients, 1 terminal « bot ».

> **Règles de saisie** : le client envoie ce que tu tapes, tel quel (pas de `/`). Les textes de `MSG` et `BIO` sont en
> **ASCII sans accent** (le protocole l'impose) : écris `salut on joue ?`, pas `salut, on joue à l'awalé ?`.
> Les verbes ne sont pas sensibles à la casse.

---

## 0. Préparation (avant d'arriver, 5 minutes)

```bash
make clean && make                         # doit finir sans aucun warning
rm -rf saves                               # classement et sauvegardes vides pour la démo
make test_protocol test_mgr test_save test_elo test_net
for t in test_protocol test_mgr test_save test_elo test_net; do ./$t 2>/dev/null | tail -1; done
python3 test_srv.py ./server 9900          # ~1 minute : lance-le AVANT la démo, garde la dernière ligne affichée
```

Dernier résultat vérifié de `test_srv.py` : **734 checks, 0 échec**. À relancer avant la démo : si le chiffre change, annonce
le nouveau.

Disposition des terminaux (ouvre-les tous avant, même dossier) :

| Terminal | Commande | Rôle |
|---|---|---|
| **S** | `./server 9777` | le serveur : on y voit connexions, parties sauvegardées, abandons |
| **A** | `./client 127.0.0.1 9777` | alice |
| **B** | `./client 127.0.0.1 9777` | bob |
| **C** | `./client 127.0.0.1 9777` | carol (spectatrice) |
| **D** | `./client 127.0.0.1 9777` | dave (inconnu des autres, pour les erreurs et le privé) |
| **F** | (libre) | bot, `ls saves`, rejeu |

Ne connecte rien d'autre que le serveur avant le début (A à D se connectent à la minute 1).

---

## 1. Introduction : l'architecture (1 min, sans taper)

Montre `README.md` ou dis simplement :

- **Un serveur, une boucle `select()`** : une seule thread surveille tous les sockets (20 clients, 10 parties au maximum, tableaux fixes, pas de `malloc`).
- **Protocole texte, une ligne par message** (`protocol.md`) : trois familles, **requêtes** (`MOVE 3`), **réponses** (`OK …` / `ERR …`), **événements** (`EVT …`, que le serveur envoie sans qu'on les demande).
- **Modules séparés** : `awale.c` (règles pures, aucun réseau), `net.c` (sockets, découpage des lignes), `protocol.c` (fonctions pures), `client_mgr.c` / `game_mgr.c` (tables), `save.c`, `elo.c`, `server.c` (commandes).
- **Le client** affiche les événements **sans qu'on appuie sur Entrée** (`select` sur le clavier et la socket) et dessine le plateau.

---

## 2. Connexion et salon (1 min)

| Terminal | Tape | Tu dois voir |
|---|---|---|
| A | `LOGIN alice` | `OK LOGIN alice` |
| B | `LOGIN bob` | `OK LOGIN bob` ; **chez alice, sans rien taper** : `EVT JOIN bob` |
| A | `LIST` | `OK LIST 2 alice:FREE bob:FREE` |
| B | `WHO` | `OK WHO bob LOGGED_IN` |
| D | `LIST` | `ERR 403 command not allowed in your current state` (pas encore connecté) |
| D | `LOGIN alice` | `ERR 101 username already taken` |
| D | `LOGIN dave` | `OK LOGIN dave` |

À dire : **un événement arrive tout seul** (`EVT JOIN`) ; chaque commande est contrôlée selon l'**état** du client (connecté, dans le salon, en partie).

---

## 3. Messages privés et bio (1 min)

| Terminal | Tape | Tu dois voir |
|---|---|---|
| A | `MSG bob salut on joue ?` | `OK MSG bob` ; chez bob : `EVT MSG alice salut on joue ?` |
| A | `MSG alice test` | `ERR 404 invalid argument` (pas à soi-même) |
| B | `BIO ADD Etudiant a l INSA` | `OK BIO 1` |
| A | `BIO GET bob` | `OK BIO bob 1 Etudiant a l INSA` |
| A | `BIO ADD` suivi d'une ligne contenant le caractère barre verticale | `ERR 404 invalid argument` (cette barre sépare les lignes dans `BIO GET`) |

À dire : une ligne de bio fait **40 caractères au maximum** et une bio **10 lignes** : c'est ce qui garantit que `BIO GET` tient toujours en **une seule ligne de 512 octets** (limite du protocole).

---

## 4. Une partie (2 min)

| Terminal | Tape | Tu dois voir |
|---|---|---|
| A | `CHALLENGE bob` | `OK CHALLENGE bob` ; chez bob : `EVT CHALLENGE alice` |
| B | `ACCEPT` | `OK ACCEPT 1` ; **les deux** : `EVT START 1 bob alice <premier>` puis le **plateau dessiné** |

Rappel des camps : **bob (qui a accepté) = joueur 1 = cases 1 à 6**, **alice (qui a défié) = joueur 2 = cases 7 à 12**. Le premier joueur est tiré au hasard : lis `Tour de …` sous le plateau.

Joue 2 ou 3 coups (celui dont c'est le tour tape `MOVE 3` pour bob, `MOVE 9` pour alice ; l'autre voit le nouveau plateau tout seul), puis montre les **erreurs** :

| Qui | Tape | Résultat |
|---|---|---|
| celui qui n'a **pas** la main | `MOVE 4` | `ERR 301 not your turn` |
| celui qui a la main | `MOVE 13` | `ERR 302 pit out of range (1-12)` |
| celui qui a la main | `MOVE` + case de l'adversaire | `ERR 303 this pit is not yours` |
| celui qui a la main | `MOVE x` | `ERR 402 malformed command` |
| A (en partie) | `CHALLENGE dave` | `ERR 403 command not allowed in your current state` |
| D | `CHALLENGE alice` | `ERR 203 target is already in a game` |
| D puis C | D : `CHALLENGE carol` ; C : `REFUSE` | carol reçoit `EVT CHALLENGE dave`, puis dave reçoit `EVT REFUSED carol` (à faire après la section 5 si carol est connectée) |

À dire : les règles sont dans `awale.c` (le serveur ne fait que traduire la case 1-12 du protocole en 0-11 du moteur) ; plusieurs parties peuvent tourner **en même temps** sans se mélanger (testé avec 10 parties simultanées).

---

## 5. Spectateur et mode privé (1,5 min)

La partie alice/bob est toujours en cours.

| Terminal | Tape | Tu dois voir |
|---|---|---|
| C | `LOGIN carol` | `OK LOGIN carol` |
| C | `GAMES` | `OK GAMES 1 1:bob:alice` |
| C | `WATCH 1` | `OK WATCH 1` + le plateau |
| B ou A | un `MOVE` valide | **carol reçoit chaque plateau** |
| B | `PRIVATE ON` | `OK PRIVATE ON` ; **carol** : `EVT UNWATCH 1` (retirée tout de suite) |
| C | `GAMES` | `OK GAMES 0` (la partie est **invisible**) |
| C | `WATCH 1` | `ERR 207 no such game` (« elle n'existe pas » : rien ne fuit sur qui joue contre qui) |
| B | `FRIEND ADD carol` | `OK FRIEND 1` |
| C | `WATCH 1` | `OK WATCH 1` + plateau (une amie peut regarder) |
| B | `FRIEND LIST` | `OK FRIEND 1 carol` |

À dire : le mode privé est la réponse à un problème de **vie privée** que j'avais repéré : sans lui, n'importe qui voit toutes les parties.
Règle : pour qu'une partie soit regardable, **chacun des deux joueurs** doit être en mode public ou avoir le spectateur dans sa liste d'amis. L'amitié est **à sens unique**.

---

## 6. Déconnexion brutale en pleine partie (1 min)

Dans le terminal **A** (alice, en partie) : **CTRL-C**.

- **bob** et **carol** reçoivent `EVT OVER 1 <s1> <s2> ABORT alice`, puis `EVT LEFT alice`.
- **Dans S** : le serveur logue le départ et **continue**.
- **B** : `WHO` donne `OK WHO bob LOGGED_IN`. Bob est revenu dans le salon, il peut défier quelqu'un d'autre.
- **F** : `ls saves` → rien (ou le dossier n'existe pas encore) : **une partie abandonnée n'est ni sauvegardée ni notée**.

Relance alice (terminal A) : `./client 127.0.0.1 9777` puis `LOGIN alice`. **Bob** : `PRIVATE OFF`.

---

## 7. Fin de partie, classement Elo, sauvegarde et rejeu (2 min)

Jouer 100 coups à la main est trop long : un **bot** joue une partie entière en 2 secondes.

**Terminal F :**

```bash
python3 demo_bot.py 9777 bot1 bot2
```

Sortie attendue (les scores varient) :

```
EVT OVER 2 25 6 WIN bot2
bot1: EVT RATING 2 1000 984
bot2: EVT RATING 2 1000 1016
```

À dire : à la fin d'une partie normale, **chaque joueur reçoit sa nouvelle note** (`EVT RATING`) : formule Elo, départ 1000, K = 32, ce que l'un gagne l'autre le perd.

**Terminal B (ou autre) :**

| Tape | Tu dois voir |
|---|---|
| `RANK` | `OK RANK 2 bot2:1016:1:0:0 bot1:984:0:1:0` |
| `RATING bot1` | `OK RATING bot1 984 0 1 0` |

**Terminal F :**

```bash
ls saves                                              # un game_<date>_<id>.txt + ratings.txt
cat saves/game_*.txt                                  # joueurs, qui commence, liste des coups, score, résultat
./client --replay saves/game_*.txt                    # rejeu : Entrée = coup suivant (CTRL-C pour finir)
./client --replay saves/game_*.txt < /dev/null | tail -4      # rejeu complet d'un coup
sed 's/^score [0-9]*/score 99/' saves/game_*.txt > /tmp/bad.txt
./client --replay /tmp/bad.txt < /dev/null | tail -2          # fichier truqué : "Corrupted save: replay gives 25-6, the file says 99-6"
```

À dire : le fichier ne contient **que les coups** ; le rejeu les rejoue avec les **règles de `awale.c`**, donc un fichier modifié à la main (coup illégal, score ou vainqueur faux) est **détecté**. Le rejeu se fait **hors ligne**, sans serveur.

**Persistance (30 s, optionnel)** : dans S, **CTRL-C** puis `./server 9777` ; terminal B : `RANK` (reconnecte-toi avec `./client` puis `LOGIN bob`). Les notes sont **retrouvées** (fichier `saves/ratings.txt`).

---

## 8. Qualité et conclusion (1 min)

- Montre la dernière ligne de chaque test (préparés en section 0) : `test_protocol`, `test_mgr`, `test_save`, `test_elo`, et `test_srv.py` (**734 checks, 0 échec**) : de **vraies connexions TCP**, plusieurs parties à la fois, clients qui plantent, spectateurs, privé, Elo, redémarrage du serveur. Pour plusieurs fonctions, j'ai **cassé volontairement** le serveur pour vérifier que les tests le voient.
- Fonctions du sujet : lobby, défis, parties simultanées, client avec `select`, déconnexion propre. Extensions : `MSG`, `GAMES`/`WATCH`, `BIO`, sauvegarde et rejeu, mode privé et amis, classement Elo.

**Limites à annoncer toi-même (c'est un point fort, pas une faiblesse)** :

1. **Pas d'authentification** : un nom n'est pas une identité. Quand `bob` part, quelqu'un d'autre peut devenir `bob` et hériter de sa place dans une liste d'amis ou de sa note.
2. **Le moteur autorise des parties infinies** (aucune règle de répétition) : mon bot de test a bouclé à 22-22. Au-delà de 1000 coups, la partie n'est pas sauvegardée.
3. **Données conservées sur le disque du serveur** : noms et coups des parties terminées non privées, notes Elo. Les messages `MSG` et les bios ne sont **jamais** écrits (ni fichier, ni log).
4. Les bios, listes d'amis et le mode privé sont **perdus à la déconnexion** (en mémoire seulement).
5. Les abandons ne sont pas notés : on peut quitter pour éviter une défaite.
6. Pas de limite de débit : un client peut spammer `MSG`.
7. Texte en **ASCII** seulement (accents refusés).

---

## Chronométrage (total : 10 min)

| # | Section | Durée |
|---|---|---|
| 1 | Architecture | 1:00 |
| 2 | Connexion et salon | 1:00 |
| 3 | `MSG` et `BIO` | 1:00 |
| 4 | Une partie et ses erreurs | 2:00 |
| 5 | Spectateur et mode privé | 1:30 |
| 6 | Déconnexion brutale | 1:00 |
| 7 | Bot, Elo, sauvegarde, rejeu | 1:30 |
| 8 | Tests, limites, conclusion | 1:00 |

Si tu as du retard : saute la persistance (section 7) et la partie « refus » (section 4). Si tu as de l'avance : montre le redémarrage du serveur et `FRIEND DEL carol` en pleine partie (carol reçoit `EVT UNWATCH 1`).

---

## Si ça se passe mal

| Problème | Solution |
|---|---|
| `bind: Address already in use` | ancien serveur actif : `pkill server`, ou autre port (`./server 9778`, adapter les clients et le bot) |
| Un nom est déjà pris (`ERR 101`) | un ancien client est encore connecté : le fermer (CTRL-C) ou changer de nom |
| Le bot affiche « did not end in 400 moves » | la partie a bouclé : relance simplement `python3 demo_bot.py 9777 bot1 bot2` (les noms sont libres, le bot ayant quitté) |
| Le bot : `bot1: ERR 101` | relance avec d'autres noms : `python3 demo_bot.py 9777 b3 b4` |
| Le client s'affiche mal / se fige | `nc 127.0.0.1 9777` fait exactement la même chose (le protocole est du texte brut) |
| Un événement tarde | normal : il apparaît dès que le serveur l'envoie, sans appui sur Entrée ; sinon vérifie le bon terminal |

## Questions probables

- **Pourquoi `select()` plutôt que des threads ?** Un seul fil : pas de verrous, pas de course entre threads, et la table des clients est simple ; suffisant pour 20 clients.
- **Comment gérer les messages coupés ou groupés en TCP ?** Chaque client a un tampon (`line_buf_t`) : on découpe sur `\n`, une lecture peut apporter plusieurs lignes ou une demi-ligne (testé).
- **Pourquoi un protocole texte ?** On peut tout tester avec `nc` dès le premier jour, et déboguer en lisant les lignes.
- **Que se passe-t-il si le serveur est plein ?** `ERR 501 server full` puis fermeture ; 21ᵉ client testé.
- **Un client peut-il tricher sur les coups ?** Non : toutes les règles sont vérifiées côté serveur (`awale.c`), le client n'envoie qu'un numéro de case.
