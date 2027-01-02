# LP25 : compte rendu des corrections

## En bref

Le serveur ne compilait pas, à cause d’une variable `ftp_client` jamais déclarée. Il est corrigé. Le client reste à assembler avec les fichiers de l’équipe qui n’ont pas été fournis (`include/*.h` et `src/client/`).

## Problèmes trouvés

- `server.c` ne compilait pas.
- Deux authentifications étaient mélangées : `AUTH` vérifiait le mot de passe mais n’était jamais appelée, et `USER`/`PASS` acceptait n’importe quel mot de passe.
- Le serveur écoutait sur le port 2121 par défaut, alors que le README indiquait 8888 pour le client.
- Un envoi interrompu pouvait laisser le serveur en attente indéfiniment.

## Modifications

| Fichier | Ce qui a changé |
| --- | --- |
| `server.c` | Authentification `AUTH` seule, port 8888 par défaut, clients servis l’un après l’autre, retrait de `USER`/`PASS` et des fonctions réseau inutilisées |
| `transfert.c` | Connexion coupée si un envoi échoue |
| `compress.c` | Vérification des réglages de compression à la compilation |
| `ui.c` | `ui_init(UIConfig *cfg)`, saisie masquée du mot de passe, connexion à la validation avec Entrée(pour tout ça je l'ai mis dans `new_ui.c`) |
| `README.md`, `Choix.md` | Documentation mise à jour |
| `ui_ajouts.h` (nouveau) | Structure `UIConfig` à coller dans `include/ui.h` |
| `main_exemple.c` (nouveau) | Modèle de `main` côté client |

## Consignes sur l’interface

Les paramètres de `ui_init` sont regroupés dans une structure passée par pointeur, comme demandé. Deux ajouts vont au-delà de l’appel de la fonction : la saisie du mot de passe et l’appel à `connect_server`. Sans eux, l’interface ne pouvait pas transmettre le mot de passe avant la connexion. L’IP et le port sont toujours fixés par `main`.

## Tests réalisés

Avec des en-têtes et des fonctions client reconstitués : refus de trois mauvais mots de passe, reconnexion réussie, affichage de la liste distante et deux envois compressés par un petit script. L’envoi depuis l’interface n’a pas été testé.

## Reste à faire

- [ ] Coller `ui_ajouts.h` dans `include/ui.h`, à la place de l’ancien prototype.
- [ ] Fusionner `main_exemple.c` avec le `main` du client.
- [ ] Lancer `make` avec les vrais fichiers et corriger les erreurs éventuelles.
- [ ] Implémenter le téléchargement, la suppression, le mode `-m`, la gestion de `^C` côté serveur et la journalisation.
- [ ] Indiquer à l’équipe le retrait de `USER`/`PASS`.
