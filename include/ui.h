#ifndef UI_H
#define UI_H

/* https://www.compart.com/fr/unicode/category/So */
#define symb_ENTER "\u21B2" // =  ↲   | ou \23CE = ⏎ à choisir
#define symb_UARROW "\u2191" // = ↑
#define symb_DARROW "\u2193" // =  ↓
#define symb_SPACE "\u23b5" // = ⎵
#define symb_TAB "\u21B9" // = ⇥
#define symb_DEL "\u232b" // ⌫ faire attention ça prend 2 espaces et pas 1
#define symb_is_select "\u203b" // ※
#define symb_current_select "\u21e8"// ⇨
#include <stdint.h>
#include <wchar.h>
#include <curses.h>
#include <signal.h>
#include <stdlib.h>
#include <stdio.h>
#include <unistd.h>
#include <errno.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>
#include <locale.h>

typedef struct {
    char *name;
    char type;
    uint64_t size;
    int selected;
} UIFileEntry;

typedef int (*UIUploadFile)(int sock, const char *path);
typedef int (*UIRefreshServerFiles)(int sock, UIFileEntry **files,
                                    int *file_count);

typedef struct {
    int R;
    int G;
    int B;
} color;

typedef struct {
    int lines;
    int columns;
} BoxSize;
void ui_init(char* server_cwd, char* server_ip, int server_port,
             int sock, UIFileEntry* server_files, int server_total,
             UIUploadFile upload_file,
             UIRefreshServerFiles refresh_server_files);

#endif