#ifndef _XOPEN_SOURCE
#define _XOPEN_SOURCE 700
#endif
#include "../../include/ui.h"
/* Code basé sur la documentation de ncurses notament https://invisible-island.net/ncurses/ncurses-intro.html */
static void finish(int sig);


BoxSize ui_init(){
    (void) signal(SIGINT, finish);      /* arrange interrupts to terminate */
    (void) initscr();      /* initialize the curses library */
    keypad(stdscr, TRUE);  /* enable keyboard mapping */
    (void) nonl();         /* tell curses not to do NL->CR/NL on output */
    (void) cbreak();       /* take input chars one at a time, no wait for \n */
    (void) echo();         /* echo input - in color */
    BoxSize default_box;
    getmaxyx(stdscr, default_box.lines, default_box.columns);
    if (default_box.lines < 24 || default_box.columns < 80) {
        endwin();
        fprintf(stderr, "Terminal trop petit : %d lignes x %d colonnes "
                        "(minimum 24 x 80).\n",
                default_box.lines, default_box.columns);
        exit(EXIT_FAILURE);
    }
    return default_box;
}

//Parceque HEX > rgb :3
//Pas de vérification de la validité de HEX, les couleurs étants hardcodés
color HEX_to_RGB(char HEX[6]) {
    color c = {0, 0, 0};
    sscanf(HEX, "%2x%2x%2x", &c.R, &c.G, &c.B);
    return c;
}
void new_color(int index, color c, int BG){
    init_color(index, c.R*1000/255, c.G*1000/255, c.B*1000/255);
    init_pair(index, index, BG);

}

//gere l'affichage d'un chemin dans une fenetre ncurses, en tronquant le chemin si il est trop long pour la fenetre
int ui_print_path(WINDOW *win, int y, int x, const char *path){
    
    if (win == NULL || path == NULL)
        return ERR;

    int rows, cols;
    getmaxyx(win, rows, cols);

    /* Garde une colonne pour la bordure droite. */
    if (y < 0 || y >= rows || x < 0 || x >= cols - 1)
        return ERR;

    int available = cols - x - 1;
    size_t path_len = strlen(path);

    if (path_len <= (size_t)available)
        return mvwaddnstr(win, y, x, path, (int)path_len);

    if (available <= 3)
        return mvwaddnstr(win, y, x, "...", available);

    size_t suffix_limit = (size_t)available - 3;
    const char *suffix = NULL;

    for (const char *p = path; *p != '\0'; ++p) {
        if ((*p == '/' || *p == '\\') && strlen(p) <= suffix_limit) {
            suffix = p;
            break;
        }
    }
    

    if (mvwaddnstr(win, y, x, "...", 3) == ERR)
        return ERR;

    if (suffix == NULL)
        return OK; /* Aucun nom entier ne tient après les points. */

    return mvwaddnstr(win, y, x + 3, suffix, (int)strlen(suffix));
}


int next_commande(WINDOW *default_win,const char *chaine, int *col, int *Line){
    if (default_win == NULL || chaine == NULL || col == NULL || Line == NULL ||
        *col < 0 || *Line < 0)
        return ERR;

    mbstate_t etat = {0};
    const char *p = chaine;
    int largeur = 0;

    while (*p != '\0') {
        wchar_t caractere;
        size_t octets = mbrtowc(&caractere, p, MB_CUR_MAX, &etat);

        if (octets == (size_t)-1 || octets == (size_t)-2)
            return ERR; /* Séquence multioctet invalide ou incomplète. */

        int colonnes = wcwidth(caractere);
        if (colonnes < 0)
            return ERR;

        largeur += colonnes;
        p += octets;
    }

    int largeur_fenetre = getmaxx(default_win) - 1;
    if (largeur_fenetre <= 1 || largeur > largeur_fenetre - 1)
        return ERR;

    if (*col + largeur >= largeur_fenetre) {
        *Line += 2;
        *col = 1;
    }

    if (*Line >= getmaxy(default_win) - 1)
        return ERR;

    if (mvwprintw(default_win, *Line, *col, "%s", chaine) == ERR)
        return ERR;

    *col += largeur;
    return largeur;
}
void print_controls_bellow_in(WINDOW *top_win, WINDOW *default_win) {
    wattron(default_win, COLOR_PAIR(12));
    //on se déplace en dessous des boites

    int Line=getmaxy(top_win)+1;
    mvwprintw(default_win, Line-1, 1, "Commandes :");
    //codes unicode pour les flèches : \u2190 \u2191 \u2192 \u2193
    int col=1;
    if  (next_commande(default_win,"[ "symb_UARROW" / "symb_DARROW" ] : Naviguer    |    ",&col,&Line) == ERR
        || next_commande(default_win, "[ "symb_ENTER" ] : Ouvrir    |    ",&col, &Line) == ERR
        || next_commande(default_win, "[ "symb_SPACE" ] : Choisir    |    ",&col, &Line) == ERR
        || next_commande(default_win, "[ "symb_TAB" ] : Changer de joueur    |    ",&col, &Line)  == ERR
        || next_commande(default_win, "[ U ] : Envoyer ()    |    ",&col, &Line)  == ERR
        || next_commande(default_win, "[ Z ] : Envoyer (compressé)    |    ",&col, &Line)  == ERR
        || next_commande(default_win, "[ D ] : Télécharger    |    ",&col, &Line)  == ERR
        || next_commande(default_win, "[ R ou "symb_DEL"  ] : Supprimer    |    ",&col, &Line)  == ERR
        || next_commande(default_win, "[ ^X ] : Quitter",&col, &Line) == ERR
        )
    {
        wattroff(default_win, COLOR_PAIR(12));
        return;
    }

    wattroff(default_win, COLOR_PAIR(12));

}


void print_cwd(WINDOW *win, int page, int par_page, struct dirent **liste, int total) {
    int debut = page * par_page;
    int fin = debut + par_page;
    if (fin > total) fin = total;

    mvwprintw(win, 2, 1, "Page %d (éléments %d à %d sur %d)", page + 1, debut + 1, fin, total); //moin de 80char pas besoin de verif de tailles
    struct stat st;
    for (int i = debut; i < fin; i++) {
        stat(liste[i]->d_name, &st);
        switch (st.st_mode & S_IFMT) {
            case S_IFDIR:
                mvwprintw(win, i - debut + 3, 1, "[D]");
                break;
            case S_IFREG:
                mvwprintw(win, i - debut + 3, 1, "[F]");
                break;
            case S_IFLNK:
                mvwprintw(win, i - debut + 3, 1, "[L]");
                break;
            default:
                mvwprintw(win, i - debut + 3, 1, "[?]");
                break;
        }
        mvwprintw(win, i - debut + 3, 5, "%s", liste[i]->d_name);
    }
}

void init_colors(){ //hardcodé
    //0...7 déja pris par les couleurs de base (pas belles), on commence à 8
    if (!has_colors()) {
        fprintf(stderr, "Erreur : Votre terminal ne supporte pas les couleurs\n");
        exit(EXIT_FAILURE);
    }
    new_color(8, HEX_to_RGB("FF0000"), COLOR_BLACK); //Red
    new_color(9, HEX_to_RGB("00FFFF"), COLOR_BLACK); //Cyan
    new_color(10, HEX_to_RGB("FF00FF"), COLOR_BLACK); //Violet
    new_color(11, HEX_to_RGB("676767"), COLOR_BLACK); //grey
    new_color(12, HEX_to_RGB("FFFF00"), COLOR_BLACK); //Yellow
    new_color(13, HEX_to_RGB("00FF00"), COLOR_BLACK); //Green
}

void LoginUI(WINDOW *DefaultBox, int port){
    
    char local_cwd[4096]; //récupere le current working directory et le prepare
        if (getcwd(local_cwd, sizeof(local_cwd)) == NULL) {
            fprintf(stderr, "Erreur lors de la récupération du répertoire courant : %s\n", strerror(errno));
            exit(EXIT_FAILURE);
        }
    if (has_colors()) {
        /*---*/
        if (DefaultBox != NULL) {
            
            wborder(DefaultBox, ACS_VLINE, ACS_VLINE, ACS_HLINE, ACS_HLINE,ACS_ULCORNER, ACS_URCORNER, ACS_LLCORNER, ACS_LRCORNER);
            mvwprintw(DefaultBox, 0,getmaxx(DefaultBox)/2-25/2,"UTBM A2026  |  CRÉDIT 03");
            wattron(DefaultBox, COLOR_PAIR(12) | A_BOLD);
            mvwprintw(DefaultBox,getmaxy(DefaultBox)/2-4,getmaxx(DefaultBox)/2-16/2,"LP25 SERVEUR FTP");
            wattroff(DefaultBox, COLOR_PAIR(12) | A_BOLD);

            wattron(DefaultBox, COLOR_PAIR(10) | A_BOLD);
            mvwprintw(DefaultBox,getmaxy(DefaultBox)/2-3,getmaxx(DefaultBox)/2-25/2,"* TRANSFERT DE FICHIERS *");
            wattroff(DefaultBox, COLOR_PAIR(10) | A_BOLD);

            wattron(DefaultBox, COLOR_PAIR(9) | A_BOLD);
            /* tout est a saisir par l'utilisateur ici */
            mvwprintw(DefaultBox,getmaxy(DefaultBox)/2-1,getmaxx(DefaultBox)/2-25/2+1,"SERVEUR       : XX:XXX:X:XX:%d",port);
            mvwprintw(DefaultBox,getmaxy(DefaultBox)/2,getmaxx(DefaultBox)/2-25/2+1,"SOURCE        : "); //TODO vérifié pour ne pas dépasser du cadre
            ui_print_path(DefaultBox,getmaxy(DefaultBox)/2,getmaxx(DefaultBox)/2-25/2+17, local_cwd);
            mvwprintw(DefaultBox,getmaxy(DefaultBox)/2+1,getmaxx(DefaultBox)/2-25/2+1,"MOT DE PASSE  : (pas fonctionel encore)");
            wattroff(DefaultBox, COLOR_PAIR(9) | A_BOLD);

            wattron(DefaultBox, COLOR_PAIR(13) | A_BOLD);
            mvwprintw(DefaultBox,getmaxy(DefaultBox)/2+3,getmaxx(DefaultBox)/2-18/2,"PRESS ["symb_ENTER"] TO START");
            wattroff(DefaultBox, COLOR_PAIR(13) | A_BOLD);  
            
            
        }
        else {
            fprintf(stderr, "Erreur : Fenetre(s) NULL\n");
            exit(EXIT_FAILURE);
        }
    }
    else {
        fprintf(stderr, "Erreur : Votre terminal ne supporte pas les couleurs\n");
        exit(EXIT_FAILURE);
    }

        
    /*---*/

}

void FileUI(WINDOW *DefaultBox, WINDOW *LeftBox, WINDOW *RightBox){
    if (has_colors()) {
        /*---*/
        char local_cwd[4096]; //récupere le current working directory et le prepare
        if (getcwd(local_cwd, sizeof(local_cwd)) == NULL) {
            fprintf(stderr, "Erreur lors de la récupération du répertoire courant : %s\n", strerror(errno));
            exit(EXIT_FAILURE);
        }
        else {
            wattron(LeftBox, COLOR_PAIR(11) | A_BOLD);
            wattron(RightBox, COLOR_PAIR(11) | A_BOLD);
            ui_print_path(LeftBox, 1, 1, local_cwd);
            ui_print_path(RightBox, 1, 1, local_cwd);
            wattroff(LeftBox, COLOR_PAIR(11) | A_BOLD);
            wattroff(RightBox, COLOR_PAIR(11) | A_BOLD);
        }
        if (DefaultBox != NULL && LeftBox != NULL && RightBox != NULL) {
            wattron(DefaultBox, COLOR_PAIR(8) | A_BOLD);
            wborder(DefaultBox, ACS_VLINE, ACS_VLINE, ACS_HLINE, ACS_HLINE,ACS_ULCORNER, ACS_URCORNER, ACS_LLCORNER, ACS_LRCORNER);
            wattroff(DefaultBox, COLOR_PAIR(8) | A_BOLD);

            
            char local_cwd[4096]; //récupere le current working directory et le prepare
            if (getcwd(local_cwd, sizeof(local_cwd)) == NULL) {
                fprintf(stderr, "Erreur lors de la récupération du répertoire courant : %s\n", strerror(errno));
                exit(EXIT_FAILURE);
            }
            else {
                wattron(LeftBox, COLOR_PAIR(11) | A_BOLD);
                wattron(RightBox, COLOR_PAIR(11) | A_BOLD);
                ui_print_path(LeftBox, 1, 1, local_cwd);
                ui_print_path(RightBox, 1, 1, local_cwd);
                wattroff(LeftBox, COLOR_PAIR(11) | A_BOLD);
                wattroff(RightBox, COLOR_PAIR(11) | A_BOLD);
            }
            wattron(LeftBox, COLOR_PAIR(9) | A_BOLD);
            struct dirent **liste;
            // Lit tout le dossier "." et trie par ordre alphabétique
            int total = scandir(".", &liste, NULL, alphasort);
            if (total < 0) {
                perror("scandir");
                exit(EXIT_FAILURE);
            }
            print_cwd(LeftBox, 0, getmaxy(LeftBox) - 3, liste, total);

            // Libération de la mémoire à la fin du programme
            for (int i = 0; i < total; i++) {
                free(liste[i]);
            }
            free(liste);

            wborder(LeftBox, ACS_VLINE, ACS_VLINE, ACS_HLINE, ACS_HLINE,ACS_ULCORNER, ACS_URCORNER, ACS_LLCORNER, ACS_LRCORNER);
            wattroff(LeftBox, COLOR_PAIR(9) | A_BOLD);

            wattron(RightBox, COLOR_PAIR(10) | A_BOLD);
            wborder(RightBox, ACS_VLINE, ACS_VLINE, ACS_HLINE, ACS_HLINE,ACS_ULCORNER, ACS_URCORNER, ACS_LLCORNER, ACS_LRCORNER);
            wattroff(RightBox, COLOR_PAIR(10) | A_BOLD);
            
            print_controls_bellow_in(LeftBox, DefaultBox);
            
        }
        else {
            fprintf(stderr, "Erreur : Fenetre(s) NULL\n");
            exit(EXIT_FAILURE);
        }
    }
    else {
        fprintf(stderr, "Erreur : Votre terminal ne supporte pas les couleurs\n");
        exit(EXIT_FAILURE);
    }

        
    /*---*/

}
int main(int argc, char *argv[])
{
    setlocale(LC_ALL, "");
    BoxSize default_box = ui_init();
    WINDOW *DefaultBox = stdscr; //pour la lisibilité

    WINDOW *win_local = newwin(2*default_box.lines/3, default_box.columns/2 - 1 , 0, 0);
    

    

    WINDOW *win_server = newwin(2*default_box.lines/3, default_box.columns/2 - 1 , 0, default_box.columns/2 + 1);
    /*---*/

    if (has_colors()) {
        start_color();
        init_colors();
    }
    //FileUI(DefaultBox, win_local, win_server);

    /*for (;;)
    {
        int c = getch();      //refresh, accept single keystroke of input 
        attrset(COLOR_PAIR(num % 8));
        num++;

        //process the command keystroke
    }*/

    
    int running = 1;
    int current_page = 0;
    /*
    * 0 = Login
    * 1 = Interface local/serveur
    */
    int frame=0;
    int frame_rate=1000;
    int credit=3;
    LoginUI(DefaultBox,8888);
    wtimeout(DefaultBox, frame_rate);
    while (running) {
        
        int key = wgetch(DefaultBox);

        switch (key){
            case ('x' & 0x1f): // ^X
                running = 0;
                break;
            case '\n':
            case '\r':
            case KEY_ENTER:
                switch (current_page){
                    case 0:
                        current_page++;
                        curs_set(0);
                        noecho();
                        wtimeout(DefaultBox, -1);
                        werase(DefaultBox);
                        FileUI(DefaultBox, win_local, win_server);
                        refresh();
                        wrefresh(win_local);
                        wrefresh(win_server);
                        break;
                }
                
                break;
            case ERR: //petite animation pour montrer que le programme est vivant
                wattron(DefaultBox, COLOR_PAIR(8 + frame % 6) | A_BOLD); // (8 + frame % 6) \in [8, 13]
                wborder(DefaultBox, ACS_VLINE, ACS_VLINE, ACS_HLINE, ACS_HLINE,ACS_ULCORNER, ACS_URCORNER, ACS_LLCORNER, ACS_LRCORNER);
                mvwprintw(DefaultBox, 0,getmaxx(DefaultBox)/2-25/2,"UTBM A2026  |  CRÉDIT 0%d",credit);
                wattroff(DefaultBox, COLOR_PAIR(8 + frame % 6) | A_BOLD);
                wrefresh(DefaultBox);
                frame++;


                break;
        }
    }
    finish(0);               /* we are done */

}

static void finish(int sig)
{
    endwin();

    /* do your non-curses wrapup here */

    exit(0);
}