#ifndef _XOPEN_SOURCE
#define _XOPEN_SOURCE 700
#endif

#include <curses.h>
#include <dirent.h>
#include <errno.h>
#include <inttypes.h>
#include <locale.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <wchar.h>

#include "../../include/ui.h"

#define LOCAL_CWD_SIZE 4096
#define UI_LOG_TEXT_SIZE 1024
#define MIN_TERMINAL_LINES 24
#define MIN_TERMINAL_COLUMNS 80
#define UI_COLOR_RED 8
#define UI_COLOR_CYAN 9
#define UI_COLOR_VIOLET 10
#define UI_COLOR_GRAY 11
#define UI_COLOR_YELLOW 12
#define UI_COLOR_GREEN 13
#define UI_COLOR_SELECTED 14
#define UI_COLOR_SELECTED_MARK 15
#define UI_COLOR_WHITE 16
#define LOGIN_ANIMATION_TIMEOUT 1000

typedef struct {
    int red;
    int green;
    int blue;
} UIColor;

typedef struct {
    int lines;
    int columns;
} BoxSize;

typedef struct {
    WINDOW *default_window;
    WINDOW *local_window;
    WINDOW *server_window;
    WINDOW *log_win;
    int log_enabled;
    char log_text[UI_LOG_TEXT_SIZE];
    const char *local_cwd;
    const char *server_cwd;
    UIFileEntry *local_files;
    int local_total;
    UIFileEntry **server_files;
    int *server_total;
    int current_line[2];
    int active_pane;
    int sock;
    UIUploadFile upload_file;
    UIRefreshServerFiles refresh_server_files;
} UIState;

enum {
    UI_PAGE_LOGIN,
    UI_PAGE_FILES
};

static void finish(int sig);
static void refresh_file_ui(const UIState *ui);

static UIColor hex_to_rgb(const char *hex);
static void define_color(int index, UIColor color, int background);
static void initialize_colors(void);

/* Définit la palette de couleurs utilisée par les deux panneaux. */
static UIColor hex_to_rgb(const char *hex)
{
    unsigned int red, green, blue;

    if (sscanf(hex, "%2x%2x%2x", &red, &green, &blue) != 3) {
        return (UIColor){0, 0, 0};
    }
    return (UIColor){(int)red, (int)green, (int)blue};
}

static void define_color(int index, UIColor color, int background)
{
    init_color(index, color.red * 1000 / 255,
               color.green * 1000 / 255, color.blue * 1000 / 255);
    init_pair(index, index, background);
}

static void initialize_colors(void)
{
    define_color(UI_COLOR_RED, hex_to_rgb("FF0000"), COLOR_BLACK);
    define_color(UI_COLOR_CYAN, hex_to_rgb("00FFFF"), COLOR_BLACK);
    define_color(UI_COLOR_VIOLET, hex_to_rgb("FF00FF"), COLOR_BLACK);
    define_color(UI_COLOR_GRAY, hex_to_rgb("676767"), COLOR_BLACK);
    define_color(UI_COLOR_YELLOW, hex_to_rgb("FFFF00"), COLOR_BLACK);
    define_color(UI_COLOR_GREEN, hex_to_rgb("00FF00"), COLOR_BLACK);
    define_color(UI_COLOR_SELECTED, hex_to_rgb("000000"), COLOR_WHITE);
    define_color(UI_COLOR_SELECTED_MARK, hex_to_rgb("5C3A21"), COLOR_WHITE);
    init_pair(UI_COLOR_WHITE, COLOR_WHITE, COLOR_BLACK);
}

/* Affiche un chemin en le tronquant sans couper le dernier composant. */
static int print_path(WINDOW *win, int y, int x, const char *path)
{
    int rows, columns;

    if (win == NULL || path == NULL) {
        return ERR;
    }

    getmaxyx(win, rows, columns);

    if (y < 0 || y >= rows || x < 0 || x >= columns - 1) {
        return ERR;
    }

    int available = columns - x - 1;
    size_t path_len = strlen(path);

    if (path_len <= (size_t)available) {
        return mvwaddnstr(win, y, x, path, (int)path_len);
    }

    if (available <= 3) {
        return mvwaddnstr(win, y, x, "...", available);
    }

    size_t suffix_limit = (size_t)available - 3;
    const char *suffix = NULL;

    for (const char *p = path; *p != '\0'; ++p) {
        size_t suffix_length = path_len - (size_t)(p - path);
        if ((*p == '/' || *p == '\\') && suffix_length <= suffix_limit) {
            suffix = p;
            break;
        }
    }

    if (mvwaddnstr(win, y, x, "...", 3) == ERR) {
        return ERR;
    }

    if (suffix == NULL) {
        return OK;
    }

    return mvwaddnstr(win, y, x + 3, suffix, (int)strlen(suffix));
}


static int print_command(WINDOW *default_win, const char *command,
                         int window_rows, int window_columns,
                         int *column, int *line)
{
    if (default_win == NULL || command == NULL || column == NULL ||
        line == NULL || *column < 0 || *line < 0) {
        return ERR;
    }

    mbstate_t state = {0};
    const char *position = command;
    int text_columns = 0;

    while (*position != '\0') {
        wchar_t character;
        size_t bytes = mbrtowc(&character, position, MB_CUR_MAX, &state);

        if (bytes == (size_t)-1 || bytes == (size_t)-2) {
            return ERR;
        }

        int character_columns = wcwidth(character);
        if (character_columns < 0) {
            return ERR;
        }

        text_columns += character_columns;
        position += bytes;
    }

    --window_columns;
    if (window_columns <= 1 || text_columns > window_columns - 1) {
        return ERR;
    }

    if (*column + text_columns >= window_columns) {
        *line += 2;
        *column = 1;
    }

    if (*line >= window_rows - 1) {
        return ERR;
    }

    if (mvwprintw(default_win, *line, *column, "%s", command) == ERR) {
        return ERR;
    }

    *column += text_columns;
    return text_columns;
}

static void print_controls_below(WINDOW *top_win, WINDOW *default_win)
{
    static const char *controls[] = {
        "[ " UI_SYMBOL_UP " / " UI_SYMBOL_DOWN " ] : Naviguer    |    ",
        "[ "UI_SYMBOL_RIGHTLEFT" ] : Changer de Page    |    ",
        "[ " UI_SYMBOL_ENTER " ] : Ouvrir    |    ",
        "[ " UI_SYMBOL_SPACE " ] : Choisir    |    ",
        "[ " UI_SYMBOL_TAB " ] : Changer de joueur    |    ",
        "[ U ] : Envoyer    |    ",
        "[ Z ] : Envoyer (compressé)    |    ",
        "[ D ] : Télécharger    |    ",
        "[ " UI_SYMBOL_DELETE "  ] : Supprimer    |    ",
        "[ ^X ] : Quitter"
    };
    int top_rows, window_rows, window_columns;
    int line, column = 1;
    int control_count = (int)(sizeof(controls) / sizeof(controls[0]));

    if (top_win == NULL || default_win == NULL) {
        return;
    }

    top_rows = getmaxy(top_win);
    getmaxyx(default_win, window_rows, window_columns);
    line = top_rows + 1;
    wattron(default_win, COLOR_PAIR(UI_COLOR_YELLOW));
    mvwprintw(default_win, line - 1, 1, "Commandes :");

    for (int i = 0; i < control_count; ++i) {
        if (print_command(default_win, controls[i], window_rows,
                          window_columns, &column, &line) == ERR) {
            break;
        }
    }
    wattroff(default_win, COLOR_PAIR(UI_COLOR_YELLOW));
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
    const size_t unit_count = sizeof(units) / sizeof(units[0]);
    double readable_size = (double)size;
    size_t unit = 0;

    while (readable_size >= 1024.0 && unit + 1 < unit_count) {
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
                      int current_line, int active, short base_color)
{
    int page = par_page > 0 ? current_line / par_page : 0;
    int start = page * par_page;
    int end = start + par_page;
    int columns = getmaxx(win);

    if (end > total) {
        end = total;
    }
    mvwprintw(win, 2, 1, "Page %d (éléments %d à %d sur %d)",
              page + 1, total == 0 ? 0 : start + 1, end, total);

    for (int i = start; i < end; ++i) {
        int row = i - start + 3;
        int name_x = 9;
        char size_text[32];
        int size_x;
        int is_current = active && i == current_line;
        short line_color = is_current ? UI_COLOR_SELECTED : base_color;
        attr_t line_attributes = is_current ? A_BOLD : A_NORMAL;

        wattr_set(win, line_attributes, line_color, NULL);
        /* Le fond doit etre applique avant de remplir toute la ligne. */
        mvwhline(win, row, 1, ' ', columns - 2);

        mvwaddstr(win, row, 1, is_current ? UI_SYMBOL_CURRENT : " ");
        if (files[i].selected) {
            short selected_color =
                is_current ? UI_COLOR_SELECTED_MARK : UI_COLOR_GREEN;
            wattr_set(win, line_attributes, selected_color, NULL);
        }
        mvwaddstr(win, row, 3, files[i].selected ? UI_SYMBOL_SELECTED : " ");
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



static void draw_login_screen(WINDOW *window, const char *local_cwd,
                              const char *server_ip, int port)
{
    int rows, columns;
    int center_y, center_x;

    getmaxyx(window, rows, columns);
    center_y = rows / 2;
    center_x = columns / 2;

    wborder(window, ACS_VLINE, ACS_VLINE, ACS_HLINE, ACS_HLINE,
            ACS_ULCORNER, ACS_URCORNER, ACS_LLCORNER, ACS_LRCORNER);
    mvwprintw(window, 0, center_x - 25 / 2, "UTBM A2026  |  TOKENS 03");

    wattron(window, COLOR_PAIR(UI_COLOR_YELLOW) | A_BOLD);
    mvwprintw(window, center_y - 4, center_x - 16 / 2, "LP25 SERVEUR FTP");
    wattroff(window, COLOR_PAIR(UI_COLOR_YELLOW) | A_BOLD);

    wattron(window, COLOR_PAIR(UI_COLOR_VIOLET) | A_BOLD);
    mvwprintw(window, center_y - 3, center_x - 25 / 2,
              "* TRANSFERT DE FICHIERS *");
    wattroff(window, COLOR_PAIR(UI_COLOR_VIOLET) | A_BOLD);

    wattron(window, COLOR_PAIR(UI_COLOR_CYAN) | A_BOLD);
    mvwprintw(window, center_y - 1, center_x - 25 / 2 + 1,
              "SERVEUR       : %s:%d", server_ip, port);
    mvwprintw(window, center_y, center_x - 25 / 2 + 1, "SOURCE        : ");
    print_path(window, center_y, center_x - 25 / 2 + 17, local_cwd);
    mvwprintw(window, center_y + 1, center_x - 25 / 2 + 1,
              "MOT DE PASSE  : ");
    wattroff(window, COLOR_PAIR(UI_COLOR_CYAN) | A_BOLD);

    wattron(window, COLOR_PAIR(UI_COLOR_GREEN) | A_BOLD);
    mvwprintw(window, center_y + 3, center_x - 18 / 2,
              "PRESS [" UI_SYMBOL_ENTER "] TO START");
    wattroff(window, COLOR_PAIR(UI_COLOR_GREEN) | A_BOLD);
}

static void draw_file_screen(WINDOW *default_window, WINDOW *local_window,
                             WINDOW *server_window, const char *local_cwd,
                             const char *server_cwd,
                             UIFileEntry *local_files, int local_total,
                             UIFileEntry *server_files, int server_total,
                             int local_line, int server_line, int active_pane)
{
    int local_rows = getmaxy(local_window);
    int server_rows = getmaxy(server_window);

    werase(local_window);
    werase(server_window);

    wattron(local_window, COLOR_PAIR(UI_COLOR_CYAN) | A_BOLD);
    wborder(local_window, ACS_VLINE, ACS_VLINE, ACS_HLINE, ACS_HLINE,
            ACS_ULCORNER, ACS_URCORNER, ACS_LLCORNER, ACS_LRCORNER);
    wattroff(local_window, COLOR_PAIR(UI_COLOR_CYAN) | A_BOLD);

    wattron(server_window, COLOR_PAIR(UI_COLOR_VIOLET) | A_BOLD);
    wborder(server_window, ACS_VLINE, ACS_VLINE, ACS_HLINE, ACS_HLINE,
            ACS_ULCORNER, ACS_URCORNER, ACS_LLCORNER, ACS_LRCORNER);
    wattroff(server_window, COLOR_PAIR(UI_COLOR_VIOLET) | A_BOLD);

    wattron(local_window, COLOR_PAIR(UI_COLOR_GRAY) | A_BOLD);
    print_path(local_window, 1, 1, local_cwd);
    wattroff(local_window, COLOR_PAIR(UI_COLOR_GRAY) | A_BOLD);

    wattron(server_window, COLOR_PAIR(UI_COLOR_GRAY) | A_BOLD);
    print_path(server_window, 1, 1, server_cwd);
    wattroff(server_window, COLOR_PAIR(UI_COLOR_GRAY) | A_BOLD);

    wattron(default_window, COLOR_PAIR(UI_COLOR_RED) | A_BOLD);
    wborder(default_window, ACS_VLINE, ACS_VLINE, ACS_HLINE, ACS_HLINE,
            ACS_ULCORNER, ACS_URCORNER, ACS_LLCORNER, ACS_LRCORNER);
    wattroff(default_window, COLOR_PAIR(UI_COLOR_RED) | A_BOLD);

    print_cwd(local_window, local_rows - 4, local_files, local_total,
              local_line, active_pane == 0, UI_COLOR_CYAN);
    print_cwd(server_window, server_rows - 4, server_files, server_total,
              server_line, active_pane == 1, UI_COLOR_VIOLET);
    print_controls_below(local_window, default_window);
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

static void navigate_page(int *current_line, int total, int items_per_page,
                          int direction)
{
    int page_count;
    int current_page;
    int target_page;
    int page_offset;
    int target_start;
    int target_count;

    if (total <= 0 || items_per_page <= 0) {
        return;
    }
    if (*current_line < 0 || *current_line >= total) {
        *current_line = 0;
    }

    page_count = (total - 1) / items_per_page + 1;
    current_page = *current_line / items_per_page;
    target_page = current_page + direction;
    if (target_page < 0) {
        target_page = page_count - 1;
    } else if (target_page >= page_count) {
        target_page = 0;
    }
    page_offset = *current_line % items_per_page;
    target_start = target_page * items_per_page;
    target_count = total - target_start;

    if (page_offset >= target_count) {
        page_offset = target_count - 1;
    }
    *current_line = target_start + page_offset;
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

static void draw_log_window(const UIState *ui)
{
    if (!ui->log_enabled || ui->log_win == NULL) {
        return;
    }

    werase(ui->log_win);
    wattron(ui->log_win, COLOR_PAIR(UI_COLOR_WHITE));
    box(ui->log_win, 0, 0);
    mvwaddnstr(ui->log_win, 1, 1, ui->log_text, getmaxx(ui->log_win) - 2);
    wattroff(ui->log_win, COLOR_PAIR(UI_COLOR_WHITE));
    wrefresh(ui->log_win);
}

static void set_log_message(void *context, const char *message)
{
    UIState *ui = context;

    if (ui == NULL || !ui->log_enabled || message == NULL) {
        return;
    }
    snprintf(ui->log_text, sizeof(ui->log_text), "%s", message);
    draw_log_window(ui);
}

static int send_selected_files(UIState *ui, UIUploadMode mode)
{
    int sent_file = 0;

    if (ui->active_pane != 0) {
        return 0;
    }
    for (int i = 0; i < ui->local_total; ++i) {
        if (!ui->local_files[i].selected || ui->local_files[i].type != 'F') {
            continue;
        }
        UILogMessage log_message =
            ui->log_enabled ? set_log_message : NULL;

        if (ui->upload_file(ui->sock, ui->local_files[i].name, mode,
                            log_message, ui) < 0) {
            if (sent_file) {
                if (ui->refresh_server_files(ui->sock, ui->server_files,
                                             ui->server_total) < 0) {
                    return -1;
                }
            }
            return -1;
        }
        sent_file = 1;
    }
    if (sent_file &&
        ui->refresh_server_files(ui->sock, ui->server_files,
                                 ui->server_total) < 0) {
        return -1;
    }
    if (ui->current_line[1] >= *ui->server_total) {
        ui->current_line[1] = *ui->server_total > 0
                                  ? *ui->server_total - 1
                                  : 0;
    }
    return 0;
}

static void upload_selected_files(UIState *ui, UIUploadMode mode)
{
    clearok(ui->default_window, TRUE);
    if (send_selected_files(ui, mode) < 0) {
        beep();
    }
    refresh_file_ui(ui);
}

static void download_selected_file(void)
{
}

static void refresh_file_ui(const UIState *ui)
{
    draw_file_screen(ui->default_window, ui->local_window, ui->server_window,
                     ui->local_cwd, ui->server_cwd, ui->local_files,
                     ui->local_total, *ui->server_files, *ui->server_total,
                     ui->current_line[0], ui->current_line[1],
                     ui->active_pane);
    refresh();
    wrefresh(ui->local_window);
    wrefresh(ui->server_window);
    draw_log_window(ui);
}


/* Initialise ncurses et vérifie que le terminal peut afficher les deux panneaux. */
static BoxSize initialize_terminal(void)
{
    BoxSize screen_size;

    (void)signal(SIGINT, finish);
    if (initscr() == NULL) {
        fprintf(stderr, "Initialisation de ncurses impossible.\n");
        exit(EXIT_FAILURE);
    }

    keypad(stdscr, TRUE);
    (void)nonl();
    (void)cbreak();
    (void)echo();
    getmaxyx(stdscr, screen_size.lines, screen_size.columns);

    if (screen_size.lines < MIN_TERMINAL_LINES ||
        screen_size.columns < MIN_TERMINAL_COLUMNS) {
        endwin();
        fprintf(stderr, "Terminal trop petit : %d lignes x %d colonnes "
                        "(minimum %d x %d).\n",
                screen_size.lines, screen_size.columns,
                MIN_TERMINAL_LINES, MIN_TERMINAL_COLUMNS);
        exit(EXIT_FAILURE);
    }
    return screen_size;
}

/* Dessine l'animation affichée pendant l'attente sur l'écran de connexion. */
static void draw_login_animation(WINDOW *window, const BoxSize *screen_size,
                                 int frame, int token_count, int char_typed)
{
    short color = (short)(UI_COLOR_RED + frame % 6);

    wattron(window, COLOR_PAIR(color) | A_BOLD);
    wborder(window, ACS_VLINE, ACS_VLINE, ACS_HLINE, ACS_HLINE,
            ACS_ULCORNER, ACS_URCORNER, ACS_LLCORNER, ACS_LRCORNER);
    mvwprintw(window, 0, screen_size->columns / 2 - 25 / 2,
              "UTBM A2026  |  TOKENS 0%d", token_count);
    wattroff(window, COLOR_PAIR(color) | A_BOLD);

    wmove(window, screen_size->lines / 2 + 1,
          screen_size->columns / 2 - 25 / 2 + 17 + char_typed);
    wrefresh(window);
}

void ui_init(UIConfig *cfg)
{
    BoxSize screen_size;
    UIState ui = {0};
    char local_cwd[LOCAL_CWD_SIZE];
    int current_page = UI_PAGE_LOGIN;
    int running = 1;
    int frame = 0;
    const int token_count = 3;
    int password_length = (int)strnlen(cfg->password, sizeof(cfg->password));

    /* Initialisation de ncurses et création des fenêtres. */
    setlocale(LC_ALL, "");
    screen_size = initialize_terminal();
    /* Le mot de passe ne doit pas s'afficher en clair. */
    noecho();
    ui.default_window = stdscr;
    ui.local_window = newwin(screen_size.lines * 2 / 3,
                             screen_size.columns / 2 - 1, 0, 0);
    ui.server_window = newwin(screen_size.lines * 2 / 3,
                              screen_size.columns / 2 - 1, 0,
                              screen_size.columns / 2 + 1);
    if (ui.local_window == NULL || ui.server_window == NULL) {
        fprintf(stderr, "Création des fenêtres ncurses impossible.\n");
        endwin();
        exit(EXIT_FAILURE);
    }

    /* Chargement des informations nécessaires aux panneaux. */
    if (getcwd(local_cwd, sizeof(local_cwd)) == NULL) {
        fprintf(stderr, "Répertoire local inaccessible : %s\n",
                strerror(errno));
        endwin();
        exit(EXIT_FAILURE);
    }
    if (get_local_files(&ui.local_files, &ui.local_total) < 0) {
        endwin();
        exit(EXIT_FAILURE);
    }

    ui.local_cwd = local_cwd;
    /* La liste distante reste dans la structure de main : il la voit a jour. */
    ui.server_files = &cfg->server_files;
    ui.server_total = &cfg->server_total;
    ui.upload_file = cfg->upload_file;
    ui.refresh_server_files = cfg->refresh_server_files;
    if (!has_colors()) {
        fprintf(stderr, "Erreur : Votre terminal ne supporte pas les couleurs.\n");
        endwin();
        exit(EXIT_FAILURE);
    }
    start_color();
    initialize_colors();

    if (cfg->log == 1) {
        ui.log_win = newwin(3, screen_size.columns, screen_size.lines-3, 0);
        if (ui.log_win == NULL) {
            fprintf(stderr, "Création de la fenêtre de log impossible.\n");
            endwin();
            exit(EXIT_FAILURE);
        }
        ui.log_enabled = 1;
        snprintf(ui.log_text, sizeof(ui.log_text), "Ici s'affiche les logs");
    }

    /* Affichage de l'écran d'accueil avant l'ouverture des panneaux. */
    draw_login_screen(ui.default_window, local_cwd, cfg->ip, cfg->port);
    draw_log_window(&ui);
    for (int i = 0; i < password_length; ++i) {
        mvwaddch(ui.default_window, screen_size.lines / 2 + 1,
                 screen_size.columns / 2 - 25 / 2 + 17 + i, '*');
    }
    wmove(ui.default_window, screen_size.lines / 2 + 1,
          screen_size.columns / 2 - 25 / 2 + 17);
    wtimeout(ui.default_window, LOGIN_ANIMATION_TIMEOUT);

    /* Boucle d'événements : les callbacks délèguent les opérations au client. */
    while (running) {
        int key = wgetch(ui.default_window);

        /* Saisie du mot de passe, avant le switch pour que 'u', 'z', 'd'
         * et l'espace puissent aussi en faire partie. */
        if (current_page == UI_PAGE_LOGIN) {
            int row = screen_size.lines / 2 + 1;
            int column = screen_size.columns / 2 - 25 / 2 + 17;

            if (key >= 32 && key < 127) {
                if (password_length < UI_PASSWORD_SIZE - 1) {
                    cfg->password[password_length] = (char)key;
                    mvwaddch(ui.default_window, row,
                             column + password_length, '*');
                    cfg->password[++password_length] = '\0';
                }
                continue;
            }
            if (key == KEY_BACKSPACE || key == '\b' || key == 127) {
                if (password_length > 0) {
                    cfg->password[--password_length] = '\0';
                    mvwaddch(ui.default_window, row,
                             column + password_length, ' ');
                    wmove(ui.default_window, row, column + password_length);
                }
                continue;
            }
        }

        switch (key) {
            case ('x' & 0x1f):
                running = 0;
                break;

            case '\n':
            case '\r':
            case KEY_ENTER:
                if (current_page == UI_PAGE_LOGIN) {
                    /* main se connecte avec cfg et remplit sock, server_cwd
                     * et la liste distante. En cas d'echec on reste ici. */
                    if (cfg->connect_server != NULL &&
                        cfg->connect_server(cfg) < 0) {
                        beep();
                        mvwhline(ui.default_window, screen_size.lines / 2 + 1,
                                 screen_size.columns / 2 - 25 / 2 + 17, ' ',
                                 password_length);
                        wmove(ui.default_window, screen_size.lines / 2 + 1,
                              screen_size.columns / 2 - 25 / 2 + 17);
                        password_length = 0;
                        cfg->password[0] = '\0';
                        break;
                    }
                    ui.sock = cfg->sock;
                    ui.server_cwd = cfg->server_cwd;
                    current_page = UI_PAGE_FILES;
                    curs_set(0);
                    wtimeout(ui.default_window, -1);
                    werase(ui.default_window);
                    refresh_file_ui(&ui);
                }
                break;

            case KEY_UP:
            case KEY_DOWN:
                if (current_page == UI_PAGE_FILES) {
                    int direction = key == KEY_UP ? -1 : 1;
                    int total = ui.active_pane == 0
                                    ? ui.local_total
                                    : *ui.server_total;

                    navigate_selection(&ui.current_line[ui.active_pane],
                                       total, direction);
                    refresh_file_ui(&ui);
                }
                break;

            case KEY_LEFT:
            case KEY_RIGHT:
                if (current_page == UI_PAGE_FILES) {
                    WINDOW *active_window = ui.active_pane == 0
                                                ? ui.local_window
                                                : ui.server_window;
                    int direction = key == KEY_LEFT ? -1 : 1;
                    int total = ui.active_pane == 0
                                    ? ui.local_total
                                    : *ui.server_total;
                    int items_per_page = getmaxy(active_window) - 4;

                    navigate_page(&ui.current_line[ui.active_pane], total,
                                  items_per_page, direction);
                    refresh_file_ui(&ui);
                }
                break;

            case ' ':
                if (current_page == UI_PAGE_FILES) {
                    UIFileEntry *files = ui.active_pane == 0
                                              ? ui.local_files
                                              : *ui.server_files;
                    int total = ui.active_pane == 0
                                    ? ui.local_total
                                    : *ui.server_total;

                    toggle_file_selection(
                        files, total, ui.current_line[ui.active_pane]);
                    refresh_file_ui(&ui);
                }
                break;

            case '\t':
                if (current_page == UI_PAGE_FILES &&
                    !has_selected_files(ui.local_files, ui.local_total) &&
                    !has_selected_files(*ui.server_files, *ui.server_total)) {
                    change_active_pane(&ui.active_pane);
                    refresh_file_ui(&ui);
                }
                break;

            case 'u':
                if (current_page == UI_PAGE_FILES) {
                    upload_selected_files(&ui, UI_UPLOAD_RAW);
                }
                break;

            case 'z':
                if (current_page == UI_PAGE_FILES) {
                    upload_selected_files(&ui, UI_UPLOAD_COMPRESSED);
                }
                break;

            case 'd':
                if (current_page == UI_PAGE_FILES) {
                    download_selected_file();
                }
                break;

            case ERR:
                if (current_page == UI_PAGE_LOGIN) {
                    draw_login_animation(ui.default_window, &screen_size,
                                         frame++, token_count, password_length);
                    draw_log_window(&ui);
                }
                break;
        }
    }

    finish(0);
}

static void finish(int sig)
{
    (void)sig;
    endwin();
    exit(EXIT_SUCCESS);
}
