# LP25-A26
> 1er rendu
---
## Consignes :
* [Projet LP25 - GitHub](https://github.com/KodjoTossou/lp25-a26)
* [Présentation](https://moodle.utbm.fr/pluginfile.php/354694/mod_resource/content/1/Presentation_Projet_LP25.pdf)
---
## Équipe
* Solhan POMATHIOD
* Théo POURCIN
* Isaline GECHTER
* Thibault COGORDAN
---
## Compilation
Grâce au makefile, la commande `make` génère deux exécutables :
* server situé dans bin/
* client situé dans bin/

La compilation du client nécessite la bibliothèque ncurses (sous Debian/Ubuntu :
`sudo apt install libncurses-dev`).

Depuis la racine du projet, les commandes GCC directes sont :
```sh
gcc src/main_exemple.c src/client/* src/ui/new_ui.c src/features/* -lncursesw -o client
gcc src/server/* src/features/* -o server
```

## Lancement (ajout)
```text
./bin/serveur -p <mot_de_passe> [-P port][-r racine]
./bin/client
```
Le port par défaut est 8888. L'option `-p` est obligatoire. L'option `-m` est acceptée mais pas encore implémentée : les clients sont servis l'un après l'autre. Le mot de passe circule en clair sur le réseau.


## Envoi de fichier (avancement actuel)

Le client se connecte au serveur sur `127.0.0.1:8888`. À la connexion, le
serveur envoie son répertoire courant au client sous la forme `CWD <chemin>\n`;
le client demande ensuite son contenu avec `LIST`. Le serveur renvoie les
entrées, que l'interface affiche dans le panneau distant. Le client demande
aussi le chemin local du fichier à envoyer; le serveur écrit le fichier reçu
dans son répertoire courant. Dans l'interface, les flèches déplacent le
curseur, espace marque un fichier, Tab change de panneau, `U` envoie les
fichiers réguliers marqués sans compression et `Z` les envoie compressés.
Après l'envoi, la liste distante est actualisée. `D` n'est pas encore
implémentée; quitter l'interface se fait avec `Ctrl-X`.

Le protocole de transfert sépare les commandes texte des données binaires :

```text
CWD <chemin_du_serveur>\n
LIST\n
LIST <nombre_entrees>\n
[type uint8][taille uint64 en ordre réseau][longueur_nom uint32 en ordre réseau][nom] ...
PUT <mode> <taille_en_octets> <nom_sans_espace>\n
150 Ready\n
[taille_bloc uint32 en ordre réseau][octets bruts ou compressés] ... [0 uint32]
226 Transfer complete\n
```

Le mode vaut `r` pour un transfert brut et `z` pour un transfert compressé
(RLE). La taille annoncée est toujours celle du fichier original; les blocs
compressés sont décompressés par le serveur avant l'écriture. RLE ne garantit
pas une taille réduite pour les données sans longues répétitions.

Le type des entrées distantes vaut `D` (dossier), `F` (fichier), `L` (lien
symbolique) ou `?` (autre type ou type non déterminé).

Les blocs sont traités en mémoire par morceaux de 4096 octets. Un fichier vide
est terminé par un bloc de taille zéro. Les noms contenant des espaces ou des
séparateurs de chemin sont refusés; le serveur refuse aussi d'écraser un
fichier existant et supprime le fichier partiel si le transfert échoue.

