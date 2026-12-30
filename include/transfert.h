#ifndef TRANSFER_H
#define TRANSFER_H

#include <stddef.h>
#include <stdint.h>

/* Valeurs possibles des choix fournis par le sujet (ne pas modifier). */
#define ALGO_ZLIB           1   /* bibliothèque zlib, ajouter -lz à l'édition de liens */
#define ALGO_RLE            2   /* RLE fait maison, aucune dépendance */
#define EXISTANT_ECRASER    1
#define EXISTANT_REFUSER    2
#define VIDE_ENVOYER        1
#define VIDE_IGNORER        2
#define LIEN_IGNORER        1
#define LIEN_SUIVRE_FICHIER 2   /* suit les liens vers des fichiers, pas vers des dossiers */
#define ESPACE_REFUSER      1
#define ESPACE_ENCODER      2   /* "mon fichier" devient "mon%20fichier" */

/* Réglages communs au client et au serveur. */
#ifndef CHUNK_SIZE
#define CHUNK_SIZE 4096
#endif
#ifndef COMPRESSION_ALGO
#define COMPRESSION_ALGO ALGO_RLE
#endif
#ifndef POLITIQUE_EXISTANT
#define POLITIQUE_EXISTANT EXISTANT_REFUSER
#endif
#ifndef POLITIQUE_VIDE
#define POLITIQUE_VIDE VIDE_ENVOYER
#endif
#ifndef POLITIQUE_LIEN
#define POLITIQUE_LIEN LIEN_IGNORER
#endif
#ifndef POLITIQUE_ESPACE
#define POLITIQUE_ESPACE ESPACE_REFUSER
#endif

/* Taille maximale d'un bloc une fois compressé (marge pour les deux algos). */
#define BLOC_MAX (2 * (CHUNK_SIZE) + 64)

/* Mode brut ou compression demandée pour les blocs transférés. */
typedef enum { MODE_BRUT = 'r', MODE_COMPRESSE = 'z' } transfer_mode;

/* Résultats publics : distinguer réseau, disque et conflit de destination. */
enum {
    TRANSFER_OK = 0,
    TRANSFER_ERR_NET = -1,    /* réseau ou protocole : fermer la connexion */
    TRANSFER_ERR_LOCAL = -2,  /* erreur disque */
    TRANSFER_ERR_EXISTE = -3  /* fichier déjà présent et refusé */
};

/* --- transfert.c : blocs --- */

/* Envoie le fichier : [taille htonl][données]... puis une taille 0.
 * En cas d'erreur, fermer la connexion (le flux est incomplet). */
int transfer_send_file(int sock, const char *path, transfer_mode mode);

/* Reçoit un fichier. expected_size = taille d'origine annoncée par PUT.
 * ERR_LOCAL et ERR_EXISTE : les blocs ont été consommés, la connexion
 * reste utilisable. ERR_NET : fermer la connexion. */
int transfer_recv_file(int sock, const char *path, transfer_mode mode,
                       uint64_t expected_size);

/* --- transfert.c : dossiers --- */

/* Appelé pour chaque élément, un dossier avant son contenu.
 * Retourner 0 pour continuer, autre chose pour arrêter. */
typedef int (*transfer_visit)(const char *local, const char *relatif,
                              int est_dossier, uint64_t taille, void *ctx);

int transfer_walk(const char *root, transfer_visit visit, void *ctx);
int transfer_mkdir(const char *path);
int transfer_remove(const char *path);

/* Vrai si le chemin reçu est relatif et ne contient pas ".."
 * (ne protège pas contre un lien symbolique déjà présent sur le serveur) */
int transfer_path_is_safe(const char *path);

/* Nom de fichier <-> argument de commande. 0 si ok, -1 si refusé. */
int transfer_path_encode(const char *path, char *out, size_t cap);
int transfer_path_decode(const char *arg, char *out, size_t cap);

/* --- compress.c --- */

/* Retournent la taille produite, ou -1 en cas d'erreur. */
long compress_block(const unsigned char *in, size_t n,
                    unsigned char *out, size_t cap);
long decompress_block(const unsigned char *in, size_t n,
                      unsigned char *out, size_t cap);

#endif
