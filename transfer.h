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

/* ================= CHOIX À FAIRE ================= */

/* >>> CHOIX À FAIRE 1 : taille d'un bloc en octets (piste du sujet : 4096).
 * Client et serveur DOIVENT utiliser la même valeur.
 * Écris : #define CHUNK_SIZE ...                                          */


/* >>> CHOIX À FAIRE 2 : algorithme de compression (ALGO_ZLIB ou ALGO_RLE).
 * Écris : #define COMPRESSION_ALGO ...                                    */


/* >>> CHOIX À FAIRE 3 : fichier déjà présent (EXISTANT_ECRASER ou EXISTANT_REFUSER).
 * Écris : #define POLITIQUE_EXISTANT ...                                  */


/* >>> CHOIX À FAIRE 4 : fichier vide dans un dossier (VIDE_ENVOYER ou VIDE_IGNORER).
 * Écris : #define POLITIQUE_VIDE ...                                      */


/* >>> CHOIX À FAIRE 5 : liens symboliques (LIEN_IGNORER ou LIEN_SUIVRE_FICHIER).
 * Écris : #define POLITIQUE_LIEN ...                                      */


/* >>> CHOIX À FAIRE 6 : noms avec espaces (ESPACE_REFUSER ou ESPACE_ENCODER).
 * Écris : #define POLITIQUE_ESPACE ...                                    */


/* ================================================= */

#ifndef CHUNK_SIZE
#error "CHOIX À FAIRE 1 : CHUNK_SIZE dans include/transfer.h"
#endif
#ifndef COMPRESSION_ALGO
#error "CHOIX À FAIRE 2 : COMPRESSION_ALGO dans include/transfer.h"
#endif
#ifndef POLITIQUE_EXISTANT
#error "CHOIX À FAIRE 3 : POLITIQUE_EXISTANT dans include/transfer.h"
#endif
#ifndef POLITIQUE_VIDE
#error "CHOIX À FAIRE 4 : POLITIQUE_VIDE dans include/transfer.h"
#endif
#ifndef POLITIQUE_LIEN
#error "CHOIX À FAIRE 5 : POLITIQUE_LIEN dans include/transfer.h"
#endif
#ifndef POLITIQUE_ESPACE
#error "CHOIX À FAIRE 6 : POLITIQUE_ESPACE dans include/transfer.h"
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

/* --- transfer.c : blocs --- */

/* Envoie le fichier : [taille htonl][données]... puis une taille 0.
 * En cas d'erreur, fermer la connexion (le flux est incomplet). */
int transfer_send_file(int sock, const char *path, transfer_mode mode);

/* Reçoit un fichier. expected_size = taille d'origine annoncée par PUT.
 * ERR_LOCAL et ERR_EXISTE : les blocs ont été consommés, la connexion
 * reste utilisable. ERR_NET : fermer la connexion. */
int transfer_recv_file(int sock, const char *path, transfer_mode mode,
                       uint64_t expected_size);

/* --- transfer.c : dossiers --- */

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
