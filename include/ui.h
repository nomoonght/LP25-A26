#ifndef UI_H
#define UI_H

#include <netinet/in.h>
#include <stdint.h>

#define UI_PASSWORD_SIZE 33

#define UI_SYMBOL_ENTER "\u21B2"
#define UI_SYMBOL_UP "\u2191"
#define UI_SYMBOL_DOWN "\u2193"
#define UI_SYMBOL_SPACE "\u23b5"
#define UI_SYMBOL_TAB "\u21B9"
#define UI_SYMBOL_DELETE "\u232b"
#define UI_SYMBOL_SELECTED "\u203b"
#define UI_SYMBOL_CURRENT "\u21e8"
#define UI_SYMBOL_RIGHTLEFT "\u21C6"

typedef struct {
    char *name;
    char type;
    uint64_t size;
    int selected;
} UIFileEntry;

typedef enum {
    UI_UPLOAD_RAW,
    UI_UPLOAD_COMPRESSED
} UIUploadMode;

/* Ces callbacks délèguent les échanges réseau au client. */
typedef void (*UILogMessage)(void *context, const char *message);
typedef int (*UIUploadFile)(int sock, const char *path, UIUploadMode mode,
                            UILogMessage log_message, void *log_context);
typedef int (*UIRefreshServerFiles)(int sock, UIFileEntry **files,
                                    int *file_count);

typedef struct UIConfig UIConfig;
struct UIConfig {
    char ip[INET_ADDRSTRLEN];
    int port;
    int log;
    int (*connect_server)(UIConfig *cfg);
    UIUploadFile upload_file;
    UIRefreshServerFiles refresh_server_files;
    char password[UI_PASSWORD_SIZE];
    int sock;
    const char *server_cwd;
    UIFileEntry *server_files;
    int server_total;
};

void ui_init(UIConfig *cfg);

#endif
