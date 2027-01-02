# Choix d'interface

Cette page ne reprend que les décisions de présentation et de comportement
qui ne sont pas fixées par le sujet.

## Accueil et disposition
-# A changer cest sensé etre des sessions

- L'écran d'accueil affiche le titre du projet, l'adresse du serveur et le
  répertoire local. Le compteur « TOKENS 03 » et sa bordure colorée animée
  sont des éléments décoratifs.
- Les fenêtres des panneaux occupent les deux tiers supérieurs du terminal.
  La zone inférieure reste disponible pour les commandes et leur aide.
- (ajout) Le mot de passe est saisi sur l'écran d'acceuil et masué par des `*`. La connexion n'a lieu qu'après validation avec Entrée.  
- L'animation d'accueil change de couleur toutes les secondes.

## Présentation des éléments

- Les noms sont affichés avec leur type (`D`, `F`, `L` ou `?`) et leur taille.
  Les tailles utilisent des unités lisibles, calculées par puissances de 1024.
- Les listes sont triées par ordre alphabétique et paginées selon la hauteur
  disponible; la page indique aussi la plage d'éléments affichée.
- Les chemins longs sont tronqués avec « ... » en préservant, si possible,
  leur dernier composant. Le calcul de largeur des noms tient compte des
  caractères multioctets.
- Un symbole distingue l'élément courant d'un élément sélectionné. Une
  palette dédiée différencie aussi les panneaux, les sélections et l'aide.

## Comportement des sélections

- Le changement de panneau avec Tab est bloqué tant qu'un élément reste
  sélectionné dans l'un des deux panneaux. Après un envoi, la sélection n'est
  pas effacée automatiquement.
- Pour envoyer, l'interface transmet au callback du client chaque fichier
  sélectionné ainsi que le mode demandé. En cas d'échec, elle signale le
  problème par un bip ncurses.
