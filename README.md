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
Grâce au makefile, la commande `make` génére deux éxécutable :
* server situé dans bin/
* client situé dans bin/

## Envoi de fichier (avancement actuel)

Le client se connecte au serveur sur `127.0.0.1:8888`. Il demande le chemin
local du fichier à envoyer; le serveur écrit le fichier reçu dans son
répertoire courant. Saisir `q` côté client termine la session. Cette étape
implémente uniquement l'envoi brut d'un fichier, pas l'authentification,
l'envoi de dossiers, le téléchargement, la compression ni l'interface ncurses.

Le protocole de transfert sépare les commandes texte des données binaires :

```text
PUT <taille_en_octets> <nom_sans_espace>\n
150 Ready\n
[taille_bloc uint32 en ordre réseau][octets] ... [0 uint32]
226 Transfer complete\n
```

Les blocs sont traités en mémoire par morceaux de 4096 octets. Un fichier vide
est terminé par un bloc de taille zéro. Les noms contenant des espaces ou des
séparateurs de chemin sont refusés; le serveur refuse aussi d'écraser un
fichier existant et supprime le fichier partiel si le transfert échoue.

