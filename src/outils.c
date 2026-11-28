/**
 * @file outils.c
 * @brief Outils du projet PirfC : journalisation et trames aléatoires
 *
 * Chaque trame reçue est ajoutée à un journal CSV horodaté avec :
 *   - la trame brute : les 7 messages × 24 bits Manchester tels
 *     qu'ils sont émis sur l'air (42 chiffres hexa, les syncs 011
 *     n'en font pas partie) ;
 *   - les données utiles : les 7 messages × 12 bits (21 chiffres hexa).
 *
 * La génération aléatoire produit des données utiles directement
 * utilisables avec pirfc_signal_send.
 */
#include "pirfc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#define OUTILS_MESSAGES   7    /* messages par trame */
#define OUTILS_MSG_BITS   12   /* bits utiles par message */
#define OUTILS_MSG_DIGITS 3    /* chiffres hexa utiles par message */
#define OUTILS_TS_SIZE    32   /* taille de l'horodatage formaté */

/* Valeur d'un chiffre hexa, -1 si le caractère est invalide. */
static int outils_hex_val(unsigned char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

/* Horodatage local « AAAA-MM-JJ HH:MM:SS.mmm » dans buf. */
static void outils_timestamp(char *buf, unsigned size)
{
    struct timeval tv;
    struct tm tm;
    size_t len;

    gettimeofday(&tv, NULL);
    localtime_r(&tv.tv_sec, &tm);
    if (strftime(buf, size, "%Y-%m-%d %H:%M:%S", &tm) == 0) {
        buf[0] = '\0';
        return;
    }
    len = strlen(buf);
    if (len + 5 < size) {
        snprintf(buf + len, size - len, ".%03d", (int)(tv.tv_usec / 1000));
    }
}

int pirfc_outils_log_frame(const char *path, const char *frame_hex)
{
    static const char hexdigits[] = "0123456789ABCDEF";
    int bits[OUTILS_MESSAGES * OUTILS_MSG_BITS];
    /* Brute : 2 bits Manchester par bit utile = 42 chiffres hexa. */
    char raw[OUTILS_MESSAGES * OUTILS_MSG_BITS / 2 + 1];
    char data[OUTILS_MESSAGES * OUTILS_MSG_DIGITS + 1];
    char ts[OUTILS_TS_SIZE];
    int ndigits = 0;
    int i;
    int d;
    FILE *f;

    if (path == NULL || frame_hex == NULL) {
        return -1;
    }

    /* Trame utile : 21 chiffres hexa (préfixe « 0x » accepté). */
    if (frame_hex[0] == '0' &&
        (frame_hex[1] == 'x' || frame_hex[1] == 'X')) {
        frame_hex += 2;
    }
    while (frame_hex[ndigits] != '\0' &&
           ndigits < OUTILS_MESSAGES * OUTILS_MSG_DIGITS) {
        int v = outils_hex_val((unsigned char)frame_hex[ndigits]);
        int b;

        if (v < 0) {
            return -1;
        }
        for (b = 0; b < 4; b++) {
            bits[ndigits * 4 + b] = (v >> (3 - b)) & 1;
        }
        ndigits++;
    }
    if (frame_hex[ndigits] != '\0' ||
        ndigits != OUTILS_MESSAGES * OUTILS_MSG_DIGITS) {
        return -1; /* trame trop longue, trop courte ou non hexa */
    }

    /* Données utiles, reformatées (21 chiffres, majuscules). */
    for (d = 0; d < OUTILS_MESSAGES * OUTILS_MSG_DIGITS; d++) {
        int v = 0;
        int b;

        for (b = 0; b < 4; b++) {
            v = (v << 1) | bits[d * 4 + b];
        }
        data[d] = hexdigits[v];
    }
    data[d] = '\0';

    /* Trame brute : chaque bit utile devient une paire Manchester
       (1 = « 1 0 », 0 = « 0 1 »), soit 168 bits. */
    for (d = 0; d < OUTILS_MESSAGES * OUTILS_MSG_BITS / 2; d++) {
        int v = 0;
        int b;

        for (b = 0; b < 4; b++) {
            int p = d * 4 + b;          /* position dans la trame brute */
            int bit = (p % 2 == 0) ? bits[p / 2] : !bits[p / 2];

            v = (v << 1) | bit;
        }
        raw[d] = hexdigits[v];
    }
    raw[d] = '\0';

    outils_timestamp(ts, sizeof(ts));

    /* Ajout au journal ; en-tête CSV si le fichier vient d'être créé. */
    f = fopen(path, "a");
    if (f == NULL) {
        return -1;
    }
    if (ftell(f) == 0) {
        fprintf(f, "horodatage,trame_brute,donnees_utiles\n");
    }
    i = fprintf(f, "%s,%s,%s\n", ts, raw, data);
    if (fclose(f) != 0 || i < 0) {
        return -1;
    }
    return 0;
}

int pirfc_outils_random_frame(char *frame_hex, unsigned size)
{
    static const char hexdigits[] = "0123456789ABCDEF";
    static int seeded = 0;
    int d;

    if (frame_hex == NULL || size < OUTILS_MESSAGES * OUTILS_MSG_DIGITS + 1) {
        return -1;
    }

    if (!seeded) {
        srand((unsigned)time(NULL) ^ (unsigned)getpid());
        seeded = 1;
    }
    for (d = 0; d < OUTILS_MESSAGES * OUTILS_MSG_DIGITS; d++) {
        frame_hex[d] = hexdigits[rand() % 16];
    }
    frame_hex[d] = '\0';
    return 0;
}
