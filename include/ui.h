#ifndef UI_H
#define UI_H

/* https://www.compart.com/fr/unicode/category/So */
#define symb_ENTER "\u21B2" // =  ↲   | ou \23CE = ⏎ à choisir
#define symb_UARROW "\u2191" // = ↑
#define symb_DARROW "\u2193" // =  ↓
#define symb_SPACE "\u23b5" // = ⎵
#define symb_TAB "\u21B9" // = ⇥
#define symb_DEL "\u232b" // ⌫ faire attention ça prend 2 espaces et pas 1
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
    int R;
    int G;
    int B;
} color;

typedef struct {
    int lines;
    int columns;
} BoxSize;
#endif