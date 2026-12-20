#ifndef UI_H
#define UI_H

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