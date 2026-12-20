# Choix concernant l'interface
## typedef struct ... box
on définit un type de données "box" qui concentre 2 coordonnées. Cela evite simplement de devoir gérer 2 données dans deux vcariables différentes.
la fonction `ui_init` est de type box et renvoie la taille du terminal avec lequel l'interface s'éxécute. C'est utile pour dessiner proportionellement au terminal.