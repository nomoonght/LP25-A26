#ifndef FTP_H
#define FTP_H

#include <netinet/in.h>
#include <stddef.h>

typedef enum {
    STATE_CONNECTED,
    STATE_USER_OK,
    STATE_AUTHENTICATED
} ftp_state_t;

typedef struct {
    int ctrl_fd;                 // Socket de contrôle
    int data_fd;                 // Socket de données (-1 si fermé)
    ftp_state_t state;
    char root_dir[4096];
    char cwd[4096];
    char in_buf[4096];
    size_t in_len;
} ftp_client_t;

/* Couche Network */
int net_listen(const char *ip, int port);
int net_accept(int server_fd);
int net_open_pasv_listener(int *out_port);

/* Module FTP */
void ftp_module_on_connect(ftp_client_t *client);
int  ftp_module_handle_line(ftp_client_t *client, const char *line);

#endif
