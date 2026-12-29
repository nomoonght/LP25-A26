#ifndef _XOPEN_SOURCE
#define _XOPEN_SOURCE 700
#endif
#include <inttypes.h>
#include "../../include/ui.h"
/* Code basé sur la documentation de ncurses notament https://invisible-island.net/ncurses/ncurses-intro.html */
static void finish(int sig);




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
    new_color(14, HEX_to_RGB("000000"), COLOR_WHITE ); //noir sur fond blanc
    new_color(15, HEX_to_RGB("5C3A21"), COLOR_WHITE);
    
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
        || next_commande(default_win, "[ U ] : Envoyer    |    ",&col, &Line)  == ERR
        || next_commande(default_win, "[ Z ] : Envoyer (compressé)    |    ",&col, &Line)  == ERR
        || next_commande(default_win, "[ D ] : Télécharger    |    ",&col, &Line)  == ERR
        || next_commande(default_win, "[ "symb_DEL"  ] : Supprimer    |    ",&col, &Line)  == ERR
        || next_commande(default_win, "[ ^X ] : Quitter",&col, &Line) == ERR
        )
    {
        wattroff(default_win, COLOR_PAIR(12));
        return;
    }

    wattroff(default_win, COLOR_PAIR(12));

}


static char file_type_from_mode(mode_t mode)
{
    if (S_ISDIR(mode)) {
        return 'D';
    }
    if (S_ISREG(mode)) {
        return 'F';
    }
    if (S_ISLNK(mode)) {
        return 'L';
    }
    return '?';
}

static void free_ui_files(UIFileEntry *files, int total)
{
    if (files == NULL) {
        return;
    }
    for (int i = 0; i < total; ++i) {
        free(files[i].name);
    }
    free(files);
}

static int get_local_files(UIFileEntry **files, int *total)
{
    struct dirent **entries;
    UIFileEntry *local_files;
    int entry_count = scandir(".", &entries, NULL, alphasort);

    if (entry_count < 0) {
        perror("Lecture du repertoire local impossible");
        return -1;
    }
    local_files = calloc((size_t)entry_count, sizeof(*local_files));
    if (entry_count > 0 && local_files == NULL) {
        perror("Allocation de la liste locale impossible");
        for (int i = 0; i < entry_count; ++i) {
            free(entries[i]);
        }
        free(entries);
        return -1;
    }

    for (int i = 0; i < entry_count; ++i) {
        struct stat file_info;

        local_files[i].name = strdup(entries[i]->d_name);
        if (local_files[i].name == NULL) {
            perror("Allocation d'un nom local impossible");
            free_ui_files(local_files, entry_count);
            for (int j = 0; j < entry_count; ++j) {
                free(entries[j]);
            }
            free(entries);
            return -1;
        }
        if (lstat(entries[i]->d_name, &file_info) == 0) {
            local_files[i].type = file_type_from_mode(file_info.st_mode);
            if (file_info.st_size >= 0) {
                local_files[i].size = (uint64_t)file_info.st_size;
            }
        } else {
            local_files[i].type = '?';
        }
    }

    for (int i = 0; i < entry_count; ++i) {
        free(entries[i]);
    }
    free(entries);
    *files = local_files;
    *total = entry_count;
    return 0;
}

static void format_file_size(uint64_t size, char *text, size_t capacity)
{
    static const char *units[] = {"B", "K", "M", "G", "T", "P", "E"};
    double readable_size = (double)size;
    size_t unit = 0;

    while (readable_size >= 1024.0 && unit + 1 < sizeof(units) / sizeof(units[0])) {
        readable_size /= 1024.0;
        ++unit;
    }
    if (unit == 0) {
        snprintf(text, capacity, "%" PRIu64 " B", size);
    } else {
        snprintf(text, capacity, "%.1f %sB", readable_size, units[unit]);
    }
}

static void print_file_name(WINDOW *win, int y, int x, const char *name,
                            int max_columns)
{
    mbstate_t state = {0};
    const char *position = name;
    int columns = 0;
    size_t bytes = 0;

    while (*position != '\0') {
        wchar_t character;
        size_t character_bytes =
            mbrtowc(&character, position, MB_CUR_MAX, &state);
        int character_columns;

        if (character_bytes == (size_t)-1 ||
            character_bytes == (size_t)-2) {
            memset(&state, 0, sizeof(state));
            character_bytes = 1;
            character_columns = 1;
        } else {
            character_columns = wcwidth(character);
            if (character_columns < 0) {
                character_bytes = 1;
                character_columns = 1;
            }
        }
        if (columns + character_columns > max_columns) {
            break;
        }
        columns += character_columns;
        bytes += character_bytes;
        position += character_bytes;
    }
    if (bytes > 0) {
        mvwaddnstr(win, y, x, name, (int)bytes);
    }
}

static void print_cwd(WINDOW *win, int par_page, UIFileEntry *files, int total,
                      int current_line, int active, short base_color,
                      int server_pane)
{
    int page = par_page > 0 ? current_line / par_page : 0;
    int start = page * par_page;
    int end = start + par_page;

    if (end > total) {
        end = total;
    }
    mvwprintw(win, 2, 1, "Page %d (éléments %d à %d sur %d)",
              page + 1, total == 0 ? 0 : start + 1, end, total);

    for (int i = start; i < end; ++i) {
        int row = i - start + 3;
        int columns = getmaxx(win);
        int name_x = 9;
        char size_text[32];
        int size_x;
        int is_current = active && i == current_line;
        short line_color = is_current ? 14 : base_color;
        attr_t line_attributes = is_current ? A_BOLD : A_NORMAL;

        wattr_set(win, line_attributes, line_color, NULL);
        /* Le fond doit etre applique avant de remplir toute la ligne. */
        mvwhline(win, row, 1, ' ', columns - 2);

        mvwaddstr(win, row, 1, is_current ? symb_current_select : " ");
        if (files[i].selected) {
            short selected_color;

            selected_color = is_current ? 15 : 13;

            wattr_set(win, line_attributes, selected_color, NULL);
        }
        mvwaddstr(win, row, 3, files[i].selected ? symb_is_select : " ");
        switch (files[i].type) {
            case 'D':
                mvwaddstr(win, row, 5, "[D]");
                break;
            case 'F':
                mvwaddstr(win, row, 5, "[F]");
                break;
            case 'L':
                mvwaddstr(win, row, 5, "[L]");
                break;
            default:
                mvwaddstr(win, row, 5, "[?]");
                break;
        }

        format_file_size(files[i].size, size_text, sizeof(size_text));
        size_x = columns - (int)strlen(size_text) - 2;
        if (size_x > name_x) {
            print_file_name(win, row, name_x, files[i].name,
                            size_x - name_x - 1);
            mvwprintw(win, row, size_x, "%s", size_text);
        } else {
            print_file_name(win, row, name_x, files[i].name,
                            columns - name_x - 1);
        }

        wattr_set(win, A_NORMAL, base_color, NULL);
    }
}



void LoginUI(WINDOW *DefaultBox,char* local_cwd,char* server_ip, int port){
    if (has_colors()) {
        /*---*/
        if (DefaultBox != NULL) {
            
            wborder(DefaultBox, ACS_VLINE, ACS_VLINE, ACS_HLINE, ACS_HLINE,ACS_ULCORNER, ACS_URCORNER, ACS_LLCORNER, ACS_LRCORNER);
            mvwprintw(DefaultBox, 0,getmaxx(DefaultBox)/2-25/2,"UTBM A2026  |  TOKENS 03");
            wattron(DefaultBox, COLOR_PAIR(12) | A_BOLD);
            mvwprintw(DefaultBox,getmaxy(DefaultBox)/2-4,getmaxx(DefaultBox)/2-16/2,"LP25 SERVEUR FTP");
            wattroff(DefaultBox, COLOR_PAIR(12) | A_BOLD);

            wattron(DefaultBox, COLOR_PAIR(10) | A_BOLD);
            mvwprintw(DefaultBox,getmaxy(DefaultBox)/2-3,getmaxx(DefaultBox)/2-25/2,"* TRANSFERT DE FICHIERS *");
            wattroff(DefaultBox, COLOR_PAIR(10) | A_BOLD);

            wattron(DefaultBox, COLOR_PAIR(9) | A_BOLD);
            /* tout est a saisir par l'utilisateur ici */
            mvwprintw(DefaultBox,getmaxy(DefaultBox)/2-1,getmaxx(DefaultBox)/2-25/2+1,"SERVEUR       : %s:%d",server_ip,port);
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

static void FileUI(WINDOW *DefaultBox, WINDOW *LeftBox, WINDOW *RightBox,
                   char *local_cwd, char *server_cwd,
                   UIFileEntry *local_files, int local_total,
                   UIFileEntry *server_files, int server_total,
                   int local_line, int server_line, int active_pane)
{
    if (has_colors()) {
        werase(LeftBox);
        werase(RightBox);

        wattron(LeftBox, COLOR_PAIR(9) | A_BOLD);
        wborder(LeftBox, ACS_VLINE, ACS_VLINE, ACS_HLINE, ACS_HLINE,
                ACS_ULCORNER, ACS_URCORNER, ACS_LLCORNER, ACS_LRCORNER);
        wattroff(LeftBox, COLOR_PAIR(9) | A_BOLD);
        wattron(RightBox, COLOR_PAIR(10) | A_BOLD);
        wborder(RightBox, ACS_VLINE, ACS_VLINE, ACS_HLINE, ACS_HLINE,
                ACS_ULCORNER, ACS_URCORNER, ACS_LLCORNER, ACS_LRCORNER);
        wattroff(RightBox, COLOR_PAIR(10) | A_BOLD);

        wattron(LeftBox, COLOR_PAIR(11) | A_BOLD);
        wattron(RightBox, COLOR_PAIR(11) | A_BOLD);
        ui_print_path(LeftBox, 1, 1, local_cwd);
        ui_print_path(RightBox, 1, 1, server_cwd);
        wattroff(LeftBox, COLOR_PAIR(11) | A_BOLD);
        wattroff(RightBox, COLOR_PAIR(11) | A_BOLD);

        if (DefaultBox != NULL) {
            wattron(DefaultBox, COLOR_PAIR(8) | A_BOLD);
            wborder(DefaultBox, ACS_VLINE, ACS_VLINE, ACS_HLINE, ACS_HLINE,
                    ACS_ULCORNER, ACS_URCORNER, ACS_LLCORNER, ACS_LRCORNER);
            wattroff(DefaultBox, COLOR_PAIR(8) | A_BOLD);
        }

        print_cwd(LeftBox, getmaxy(LeftBox) - 4, local_files, local_total,
                  local_line, active_pane == 0, 9, 0);
        print_cwd(RightBox, getmaxy(RightBox) - 4, server_files,
                  server_total, server_line, active_pane == 1, 10, 1);

        print_controls_bellow_in(LeftBox, DefaultBox);
    } else {
        fprintf(stderr, "Erreur : Fenetre(s) NULL\n");
        exit(EXIT_FAILURE);
    }
}

static void navigate_selection(int *current_line, int total, int direction)
{
    if (total <= 0) {
        *current_line = 0;
    } else if (direction < 0 && *current_line > 0) {
        --*current_line;
    } else if (direction > 0 && *current_line < total - 1) {
        ++*current_line;
    }
}

static void toggle_file_selection(UIFileEntry *files, int total, int current_line)
{
    if (current_line >= 0 && current_line < total) {
        files[current_line].selected = !files[current_line].selected;
    }
}

static void change_active_pane(int *active_pane)
{
    *active_pane = 1 - *active_pane;
}

static int has_selected_files(const UIFileEntry *files, int total)
{
    for (int i = 0; i < total; ++i) {
        if (files[i].selected) {
            return 1;
        }
    }
    return 0;
}

static int send_selected_files(int sock, UIFileEntry *local_files,
                               int local_total, int active_pane,
                               UIFileEntry **server_files, int *server_total,
                               int *server_line, UIUploadFile upload_file,
                               UIRefreshServerFiles refresh_server_files)
{
    int sent_file = 0;

    if (active_pane != 0) {
        return 0;
    }
    for (int i = 0; i < local_total; ++i) {
        if (!local_files[i].selected || local_files[i].type != 'F') {
            continue;
        }
        if (upload_file(sock, local_files[i].name) < 0) {
            if (sent_file) {
                refresh_server_files(sock, server_files, server_total);
            }
            return -1;
        }
        sent_file = 1;
    }
    if (sent_file && refresh_server_files(sock, server_files, server_total) < 0) {
        return -1;
    }
    if (*server_line >= *server_total) {
        *server_line = *server_total > 0 ? *server_total - 1 : 0;
    }
    return 0;
}

static void download_selected_file(void)
{
}

static void refresh_file_ui(WINDOW *DefaultBox, WINDOW *LeftBox,
                            WINDOW *RightBox, char *local_cwd,
                            char *server_cwd, UIFileEntry *local_files,
                            int local_total, UIFileEntry *server_files,
                            int server_total, int local_line, int server_line,
                            int active_pane)
{
    FileUI(DefaultBox, LeftBox, RightBox, local_cwd, server_cwd,
           local_files, local_total, server_files, server_total,
           local_line, server_line, active_pane);
    refresh();
    wrefresh(LeftBox);
    wrefresh(RightBox);
}


BoxSize box_init(){
    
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


void ui_init(char* server_cwd, char* server_ip, int server_port, int sock,
             UIFileEntry* server_files, int server_total,
             UIUploadFile upload_file,
             UIRefreshServerFiles refresh_server_files)
{
    setlocale(LC_ALL, "");
    BoxSize default_box = box_init();
    WINDOW *DefaultBox = stdscr; //pour la lisibilité
    WINDOW *win_local = newwin(2*default_box.lines/3, default_box.columns/2 - 1 , 0, 0);
    WINDOW *win_server = newwin(2*default_box.lines/3, default_box.columns/2 - 1 , 0, default_box.columns/2 + 1);
    char local_cwd[4096]; //récupere le current working directory et le prepare
    UIFileEntry *local_files = NULL;
    int local_total = 0;
    int current_line[2] = {0, 0};
    int active_pane = 0;

    if (getcwd(local_cwd, sizeof(local_cwd)) == NULL) {
        fprintf(stderr, "Erreur lors de la récupération du répertoire courant : %s\n", strerror(errno));
        exit(EXIT_FAILURE);
    }
    if (get_local_files(&local_files, &local_total) < 0) {
        exit(EXIT_FAILURE);
    }
    /*---*/

    if (has_colors()) {
        start_color();
        init_colors();
    }

    
    int running = 1;
    int current_page = 0;
    /*
    * 0 = Login
    * 1 = Interface local/serveur
    */
    int frame=0;
    int frame_rate=1000;
    int token=3;
    int char_typed=0;
    LoginUI(DefaultBox,local_cwd,server_ip,server_port);
    move(getmaxy(DefaultBox)/2+1,getmaxx(DefaultBox)/2-25/2+17);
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
                        refresh_file_ui(DefaultBox, win_local, win_server,
                                        local_cwd, server_cwd, local_files,
                                        local_total, server_files, server_total,
                                        current_line[0], current_line[1],
                                        active_pane);
                        break;
                }
                break;
            case KEY_UP: //naviguer
                if (current_page == 1) {
                    int total =
                        active_pane == 0 ? local_total : server_total;

                    navigate_selection(&current_line[active_pane], total, -1);
                    refresh_file_ui(DefaultBox, win_local, win_server,
                                    local_cwd, server_cwd, local_files,
                                    local_total, server_files, server_total,
                                    current_line[0], current_line[1],
                                    active_pane);
                }
                break;
            case KEY_DOWN: //naviguer
                if (current_page == 1) {
                    int total =
                        active_pane == 0 ? local_total : server_total;

                    navigate_selection(&current_line[active_pane], total, 1);
                    refresh_file_ui(DefaultBox, win_local, win_server,
                                    local_cwd, server_cwd, local_files,
                                    local_total, server_files, server_total,
                                    current_line[0], current_line[1],
                                    active_pane);
                }
                break;
            case ' ': //choisir
                if (current_page == 1) {
                    UIFileEntry *files =
                        active_pane == 0 ? local_files : server_files;
                    int total =
                        active_pane == 0 ? local_total : server_total;

                    toggle_file_selection(files, total,
                                          current_line[active_pane]);
                    refresh_file_ui(DefaultBox, win_local, win_server,
                                    local_cwd, server_cwd, local_files,
                                    local_total, server_files, server_total,
                                    current_line[0], current_line[1],
                                    active_pane);
                }
                break;
            case '\t': //changer de joueur
                if (current_page == 1) {
                    if (!has_selected_files(local_files, local_total) &&
                        !has_selected_files(server_files, server_total)) {
                        change_active_pane(&active_pane);
                        refresh_file_ui(DefaultBox, win_local, win_server,
                                        local_cwd, server_cwd, local_files,
                                        local_total, server_files, server_total,
                                        current_line[0], current_line[1],
                                        active_pane);
                    }
                }
                break;
            case 'u': //envoyer
                if (current_page == 1) {
                    clearok(DefaultBox, TRUE);
                    send_selected_files(sock, local_files, local_total,
                                        active_pane, &server_files,
                                        &server_total, &current_line[1],
                                        upload_file, refresh_server_files);
                    refresh_file_ui(DefaultBox, win_local, win_server,
                                    local_cwd, server_cwd, local_files,
                                    local_total, server_files, server_total,
                                    current_line[0], current_line[1],
                                    active_pane);
                }
                break;
            case 'z': //envoyer compressé
                break;
            case 'd': //telecharger
                if (current_page == 1) {
                    download_selected_file();
                }
                break;
            
            case ERR: //petite animation pour montrer que le programme est vivant
                wattron(DefaultBox, COLOR_PAIR(8 + frame % 6) | A_BOLD); // (8 + frame % 6) \in [8, 13]
                wborder(DefaultBox, ACS_VLINE, ACS_VLINE, ACS_HLINE, ACS_HLINE,ACS_ULCORNER, ACS_URCORNER, ACS_LLCORNER, ACS_LRCORNER);
                mvwprintw(DefaultBox, 0,getmaxx(DefaultBox)/2-25/2,"UTBM A2026  |  TOKENS 0%d",token);
                wattroff(DefaultBox, COLOR_PAIR(8 + frame % 6) | A_BOLD);
                move(getmaxy(DefaultBox)/2+1,getmaxx(DefaultBox)/2-25/2+17+char_typed);
                wrefresh(DefaultBox);
                frame++;


                break;
            case '\b': //supprimer
                switch (current_page){
                    case 0:
                        char_typed--;
                    case 1:

                }                
                break;
            default:
                switch (current_page){
                    case 0:
                        char_typed++;
                        break;
                    case 1:

                }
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