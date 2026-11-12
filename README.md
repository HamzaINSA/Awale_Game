# Awale_Game
TP 2/3/4 de programmation réseaux

## Parties sauvegardées et rejeu

- Quand une partie **se termine normalement** (victoire ou égalité), le serveur écrit un fichier texte
  `game_<date>-<heure>_<id>.txt` dans le dossier de sauvegarde. Par défaut `saves/` (créé au besoin) ;
  on le choisit avec `./server [port [dossier]]`.
- Le fichier contient les noms des deux joueurs, qui a commencé, la liste des coups (cases 1 à 12),
  le score et le résultat. Format détaillé dans `save.h`.
- **Les parties abandonnées** (un joueur quitte ou se déconnecte, `EVT OVER ... ABORT`) **ne sont pas sauvegardées**.
  Une partie de plus de 1000 coups n'est pas sauvegardée non plus (le serveur le note dans son log).
- **Rejeu hors ligne**, sans serveur : `./client --replay saves/<fichier>`. Le plateau s'affiche après
  chaque coup ; Entrée passe au coup suivant. Les coups sont rejoués avec les règles de `awale.c` :
  un fichier modifié à la main (coup illégal, score ou vainqueur faux) est refusé avec un message.
- **Les parties privées ne sont pas sauvegardées** : si l'un des deux joueurs est en mode privé
  (`PRIVATE ON`) quand la partie se termine, aucun fichier n'est écrit.
- **Données personnelles** : ces fichiers conservent sur le disque du serveur les noms des joueurs
  et leurs coups, sans limite de durée ; les joueurs ne sont pas prévenus pendant la partie. Les messages
  privés (`MSG`) et les bios ne sont jamais écrits dans les fichiers ni dans le log du serveur.

## Mode privé et liste d'amis

- `PRIVATE ON` / `PRIVATE OFF` (ou `PRIVATE` seul pour voir l'état) : en mode privé, seuls les **amis**
  du joueur peuvent regarder ses parties. Pour qu'une partie soit regardable, il faut que **chacun des
  deux joueurs** soit en mode public ou ait le spectateur dans sa liste.
- `FRIEND ADD <nom>`, `FRIEND DEL <nom>`, `FRIEND LIST` (10 amis au maximum). L'amitié est **à sens
  unique** : « mes amis peuvent regarder mes parties ».
- Une partie privée est **invisible** pour les autres : absente de `GAMES`, et `WATCH` répond `207`
  comme si elle n'existait pas.
- `PRIVATE ON` ou `FRIEND DEL` en pleine partie retire tout de suite les spectateurs qui n'ont plus
  le droit (`EVT UNWATCH <id>`).
- Le mode privé et la liste d'amis sont **perdus à la déconnexion**.
- **Limite connue** : il n'y a pas de mot de passe. Un nom d'utilisateur n'est donc pas une identité :
  quand `bob` est parti, n'importe qui peut se connecter sous le nom `bob` et profiter de sa place
  dans une liste d'amis.

## Classement Elo

- Chaque joueur commence à 1000. À la fin d'une partie **terminée normalement** (victoire ou égalité),
  les deux notes sont recalculées (formule Elo, K = 32 ; une égalité vaut un demi-point ; ce que l'un
  gagne, l'autre le perd). Chaque joueur reçoit `EVT RATING <id> <ancienne> <nouvelle>`.
- `RANK` : les 10 meilleurs. `RATING <nom>` : la note, les victoires, les défaites et les nuls d'un joueur.
- **Les parties abandonnées (`ABORT`) ne sont pas notées** : on peut donc quitter pour éviter une défaite.
- Les notes sont gardées dans `<dossier de sauvegarde>/ratings.txt` et retrouvées au redémarrage. Si ce
  fichier est invalide, le serveur refuse de démarrer (il ne l'écrase jamais). 100 joueurs notés au maximum.
- Les parties privées sont notées comme les autres : le classement n'expose que des noms et des notes.
- **Limite connue** : sans mot de passe, une note est attachée à un **nom**. Quelqu'un peut se connecter
  sous le nom d'un autre, ou créer plusieurs noms pour fausser le classement.
