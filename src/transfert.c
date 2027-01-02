#define _XOPEN_SOURCE 700 
#include "../../include/transfert.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <dirent.h>
#include <errno.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <ftw.h>
#include <limits.h> 
#include <sys/socket.h>

/* Écrit intégralement un tampon, même si plusieurs appels write sont nécessaires. */
static int write_all(int fd, const void *buf, size_t n){
    const unsigned char *p = buf;
    while(n>0){
        ssize_t w = write(fd, p, n);
        /* Une interruption système permet de reprendre immédiatement l'écriture. */
        if (w < 0 && errno == EINTR){
            continue;
        }
        if(w <= 0){
            return -1;
        }
        p = p + w;
        n = n - (size_t)w;
    }
    return 0;
}

/* Lit intégralement un nombre demandé d'octets ou signal une erreur. */
static int read_all(int fd, void *buf, size_t n){
    unsigned char *p = buf; 
    while(n>0){
        ssize_t r = read(fd, p, n);
        /* Une interruption système permet de reprendre immédiatement la lecture. */
        if(r<0 && errno == EINTR){
            continue;
        }
        if(r<=0){
            return -1;
        }
        p = p+r;
        n = n-(size_t)r;
    }
    return 0;
}

static int send_all(int sock, const void *buf, size_t n){
    const unsigned char *p = buf;
    while(n > 0){
        ssize_t sent = send(sock, p, n, MSG_NOSIGNAL);
        if(sent < 0 && errno == EINTR){
            continue;
        }
        if(sent <= 0){
            return -1;
        }
        p += (size_t)sent;
        n -= (size_t)sent;
    }
    return 0;
}

/* Envoie un bloc : sa taille réseau puis ses données, et zéro pour terminer. */
static int send_block(int sock, const unsigned char *data, uint32_t len){
    /* htonl garantit le même ordre des octets pour l'émetteur et le récepteur. */
    uint32_t net = htonl(len);
    if(send_all(sock, &net, sizeof net)< 0){
        return -1;
    }
    return len ? send_all(sock, data, len) : 0;
}

/* Lit le fichier local par blocs et les envoie au serveur. */
int transfer_send_file(int sock, const char *path, transfer_mode mode){
    unsigned char in[CHUNK_SIZE], packed[BLOC_MAX];
    int ret = TRANSFER_OK;
    int fd = open(path, O_RDONLY);
    if(fd < 0){
        //Le serveur attend des blocs : on coupe pour ne pas bloquer.
        shutdown(sock, SHUT_RDWR);
        return TRANSFER_ERR_LOCAL;
    }
    for(;;){
        ssize_t r = read(fd, in, sizeof in);
        if( r < 0 && errno == EINTR){
            continue;
        }
        if (r < 0){
            ret = TRANSFER_ERR_LOCAL;
            break;
        }
        if(r==0){
            if(send_block(sock, NULL, 0)< 0){
                ret = TRANSFER_ERR_NET;
            }
            break;
        }
        const unsigned char *data = in; 
        long len = r;
        if(mode == MODE_COMPRESSE){
            /* compress_block transforme les données dans le tampon packed. */
            len = compress_block(in, (size_t)r, packed, sizeof packed);
            data = packed; 
            if(len < 0){
                ret = TRANSFER_ERR_LOCAL;
                break;
            }
        }
        if(send_block(sock, data, (uint32_t)len) < 0){
            ret = TRANSFER_ERR_NET;
            break;
        }
    }
    close(fd);
    if(ret != TRANSFER_OK){
        //Flux incomplet : la connexion n'est plus utilisable.
        shutdown(sock, SHUT_RDWR);
    }
    return ret;
}

/* Reçoit les blocs, les décompresse si nécessaire et écrit un fichier temporaire. */
int transfer_recv_file(int sock, const char *path, transfer_mode mode, uint64_t expected_size){
    unsigned char buf[BLOC_MAX], plain[CHUNK_SIZE];
    char tmp[PATH_MAX];
    struct stat st; 
    int err = TRANSFER_OK, fd = -1;
    uint64_t total = 0;
    if(POLITIQUE_EXISTANT == EXISTANT_REFUSER && lstat(path, &st)==0){
        err = TRANSFER_ERR_EXISTE;
    }else{
        int n = snprintf(tmp, sizeof tmp, "%s.XXXXXX", path);
        if(n>0 && (size_t)n < sizeof tmp){
            fd = mkstemp(tmp);
        }
        if(fd < 0){
            err = TRANSFER_ERR_LOCAL;
        }
    }

    for(;;){
        uint32_t net, len;
        if(read_all(sock, &net, sizeof net)< 0){
            goto net_error;
        }
        len = ntohl(net);
        if(len == 0){
            break;
        }
        if(len>(mode == MODE_COMPRESSE ? BLOC_MAX : CHUNK_SIZE)){
            goto net_error;
        }
        if(read_all(sock, buf, len) < 0){
            goto net_error;
        }
        const unsigned char *data = buf;
        long out = (long)len;
        if(mode == MODE_COMPRESSE){
            out = decompress_block(buf, len, plain, sizeof plain);
            data = plain;
            if(out<0){
                goto net_error;
            }
        }
        total = total + (uint64_t)out;
        if(total > expected_size){
            goto net_error;
        }
        if(err == TRANSFER_OK && write_all(fd, data, (size_t)out)<0){
            err = TRANSFER_ERR_LOCAL;
        }
    }
    if(total != expected_size){
        goto net_error;
    }
    if(fd >= 0){
        if(err == TRANSFER_OK && fchmod(fd, 0644)< 0){
            err = TRANSFER_ERR_LOCAL;
        }
        /* Fermer avant de publier le fichier évite d'exposer un descripteur actif. */
        if(close(fd)<0 && err == TRANSFER_OK){
            err = TRANSFER_ERR_LOCAL;
        }
        if(err == TRANSFER_OK){
            if(POLITIQUE_EXISTANT == EXISTANT_REFUSER){
                /* link échoue si la cible a été créée entre-temps : publication atomique. */
                if(link(tmp,path)<0){
                        err = errno == EEXIST ? TRANSFER_ERR_EXISTE : TRANSFER_ERR_LOCAL;
                }
                unlink(tmp);
            }else if(rename(tmp, path)<0){
                err = TRANSFER_ERR_LOCAL;
            }
        }
        if(err != TRANSFER_OK){
            unlink(tmp);
        }
    }
    return err;
    net_error :
        if(fd >= 0){
            close(fd);
            unlink(tmp);
        }
        return TRANSFER_ERR_NET;
}

static int walk_rec(const char *local, const char *rel, transfer_visit visit, void *ctx){
    struct stat st; 
    /* lstat distingue un lien symbolique de sa cible. */
    if(lstat(local, &st)<0){
        return -1;
    }
    if(S_ISLNK(st.st_mode)){
        /* Applique la politique choisie pour les liens symboliques. */
        if(POLITIQUE_LIEN == LIEN_IGNORER){
            return 0;
        }
        if(stat(local, &st)< 0 || !S_ISREG(st.st_mode)){
            return 0;
        }
    }
    if(S_ISREG(st.st_mode)){
        /* Ignore éventuellement les fichiers vides selon la politique active. */
        if(POLITIQUE_VIDE == VIDE_IGNORER && st.st_size == 0){
            return 0;
        }
        return visit(local, rel, 0, (uint64_t)st.st_size, ctx);
    }
    if(!S_ISDIR(st.st_mode)){
        return 0; 
    }
    /* Signale le dossier avant son contenu pour permettre sa création distante. */
    int ret = visit(local, rel, 1, 0, ctx);
    if(ret != 0){
        return ret;
    }
    DIR *dir = opendir(local);
    if(!dir){
        return -1;
    }
    struct dirent *e;
    errno = 0;
    while(ret==0 && (e = readdir(dir)) != NULL){
        /* Les entrées "." et ".." ne représentent pas des éléments à parcourir. */
        if(!strcmp(e->d_name, ".")|| !strcmp(e->d_name, "..")){
            continue;
        }
        char sub_local[PATH_MAX], sub_rel[PATH_MAX];
        int a = snprintf(sub_local, sizeof sub_local, "%s/%s", local, e->d_name);
        int b = snprintf(sub_rel, sizeof sub_rel, "%s/%s", rel, e->d_name);
        if(a < 0 || b < 0 || a >= PATH_MAX || b >= PATH_MAX){
            ret = -1;
        }else{
            ret = walk_rec(sub_local, sub_rel, visit, ctx);
        }
        errno = 0;
    }
    if(ret == 0 && errno != 0){
        ret = -1;
    }
    closedir(dir);
    return ret;
}

int transfer_walk(const char *root, transfer_visit visit, void *ctx){
    /* Travaille uniquement sur un chemin absolu résolu. */
    char *abs = realpath(root, NULL);
    if(!abs){
        return -1;
    }
    char *slash = strrchr(abs, '/');
    int ret = (slash && slash[1]) ? walk_rec (abs, slash +1, visit, ctx) : -1;
    free(abs);
    return ret;
}

int transfer_mkdir(const char *path){
    struct stat st; 
    if(mkdir(path, 0755)==0){
        return 0;
    }
    if(errno == EEXIST && lstat(path, &st) == 0 && S_ISDIR(st.st_mode)){
        return 0;
    }
    return -1;
}

static int remove_one(const char *path, const struct stat *st, int type, struct FTW *ftw){
    (void)st; 
    (void)type;
    (void)ftw;
    return remove(path);
}

int transfer_remove(const char *path){
    return nftw(path, remove_one, 16, FTW_DEPTH | FTW_PHYS)== 0 ? 0 : -1;
}

int transfer_path_is_safe(const char *path){
    /* Refuse les chemins absolus et toute composante "..". */
    if(!path || !*path || *path == '/'){
        return 0;
    }
    for(const char *p = path; *p; ){
        while(*p == '/'){
            p++;
        }
        if(!*p){
            break;
        }
        if(p[0] == '.' && p[1] == '.' &&
           (p[2] == '/' || p[2] == '\0')){
            return 0;
        }
        p = strchr(p, '/');
        if(!p){
            break;
        }
    }
    return 1;
}

int transfer_path_encode(const char *path, char *out, size_t cap){
    size_t o = 0;
    for(const unsigned char *p = (const unsigned char *)path; *p; p++){
        /* Les caractères de contrôle ne peuvent pas être utilisés dans un nom. */
        if(*p < 32 || *p == 127){
            return -1;
        }
        /* Applique la politique choisie concernant les espaces. */
        if(*p == ' ' && POLITIQUE_ESPACE == ESPACE_REFUSER){
            return -1;
        }
        int esc = POLITIQUE_ESPACE == ESPACE_ENCODER && (*p == ' ' || *p == '%');
        if (o + (esc ? 3 : 1) >= cap){
            return -1;
        }
        if (esc){
            o += (size_t)snprintf(out + o, cap - o, "%%%02X", *p);
        }else{
            out[o++] = (char)*p;
        }
    }
    if(o >= cap){
        return -1;
    }
    out[o] = '\0';
    return 0;
}

int transfer_path_decode(const char *arg, char *out, size_t cap){
    size_t o = 0; 
    while(*arg){
        char c = *arg++;
        /* Décode uniquement les séquences que l'encodeur peut produire. */
        if(POLITIQUE_ESPACE == ESPACE_ENCODER && c == '%'){
            if(!strncmp(arg, "20", 2)){
                c =' ';
            }else if(!strncmp(arg, "25", 2)){
                c = '%';
            }else{
                return -1;
            }
            arg = arg + 2;
        }
        if(o+1 >= cap){
            return -1;
        }
        out[o++]=c;
    }
    if(o >= cap){
        return -1;
    }
    out[o] = '\0';
    return 0;
}
