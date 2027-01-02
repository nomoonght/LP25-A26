#include "../../include/transfert.h"

//Sans ces macros, le préprocessur les vaudrait toutes 0.
#if !defined(COMPRESSION_ALGO) || !defined(ALGO_ZLIB) || !defined(ALGO_RLE)
#error "COMPRESSION_ALGO, ALGO_ZLLIB et ALGO_RLE doivent être définis"
#endif

#if COMPRESSION_ALGO == ALGO_ZLIB
#include <zlib.h>

/* Compresse un bloc avec zlib en tenant compte de la capacité disponible. */
long compress_block(const unsigned char *in, size_t n, unsigned char *out, size_t cap){
    /* uLongf est le type attendu par l'API zlib pour la taille du tampon. */
    uLongf len = cap;
    if(compress2(out, &len, in, n, Z_DEFAULT_COMPRESSION) != Z_OK){
        return -1;
    }
    return(long)len;
}

/* Restaure un bloc zlib et signale tout format ou tampon invalide. */
long decompress_block(const unsigned char *in, size_t n, unsigned char *out, size_t cap){
    uLongf len = cap;
    if(uncompress(out, &len, in, n) != Z_OK){
        return -1;
    }
    return (long)len;
}

#elif COMPRESSION_ALGO == ALGO_RLE

//Au pire, RLE double la taille d'un bloc.
_Static_assert(BLOC_MAX >= 2 *CHUNK_SIZE, "BLOC_MAX trop petit pour le RLE");

/* Compresse les suites de mêmes octets au format [longueur][octet]. */
long compress_block(const unsigned char *in, size_t n, unsigned char *out, size_t cap){
    size_t i = 0, o = 0;
    while(i<n){
        /* Une longueur RLE est limitée à 255 octets par paire. */
        size_t run = 1;
        while(run < 255 && i + run < n && in[i + run] == in[i]){
            run++;
        }
        /* Chaque répétition nécessite exactement deux octets encodés. */
        if(o + 2 > cap){
            return -1;
        }
        out[o++] = (unsigned char)run;
        out[o++] = in[i];
        i += run;
    }
    return (long)o;
}

/* Décompresse chaque paire RLE et vérifie son format et ses limites. */
long decompress_block(const unsigned char *in, size_t n, unsigned char *out, size_t cap){
    size_t o = 0;
    /* Le format RLE contient toujours un nombre pair d'octets. */
    if(n%2 != 0){
        return -1;
    }
    for(size_t i = 0; i<n; i+=2){
        size_t run = (size_t)in[i];
        /* Une longueur nulle est invalide ; vérifier aussi le débordement. */
        if(run == 0 || run > cap - o){
            return -1;
        }
        while(run--){
            out[o++] = in[i + 1];
        }
    }
    return(long)o;
}

#else 
#error "COMPRESSION_ALGO invalide"
#endif
