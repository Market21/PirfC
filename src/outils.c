/**
 * @file outils.c
 * @brief Outils du projet PirfC : journalisation et trames aléatoires
 *
 * Chaque trame reçue est ajoutée à un journal CSV (séparateur « ; »)
 * horodaté avec trois champs :
 *   - l'heure locale ;
 *   - la commande décodée selon le protocole MCZ : mode (MAN ou AUTO),
 *     puissance, ventilation, on/off — « inconnue » si la trame ne
 *     suit pas le protocole MCZ ;
 *   - les données utiles, réduites au code de la commande (3 chiffres
 *     hexa).
 *
 * La génération aléatoire produit des données utiles directement
 * utilisables avec pirfc_signal_send.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#include "mcz_frame.h"
#include "pirfc.h"

#define OUTILS_MESSAGES 7   /* messages par trame */
#define OUTILS_MSG_DIGITS 3 /* chiffres hexa utiles par message */
#define OUTILS_TS_SIZE 32   /* taille de l'horodatage formaté */

/* Valeur d'un chiffre hexa, -1 si le caractère est invalide. */
static int outils_hex_val(unsigned char c) {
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
static void outils_timestamp(char* buf, unsigned size) {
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

/* Nombre de bits à 1 dans un nibble. */
static int outils_popcount4(int nib) {
  int n = 0;
  nib &= 0x0F;
  while (nib) {
    n += nib & 1;
    nib >>= 1;
  }
  return n;
}

/* Décodage d'une trame MCZ (21 chiffres, majuscules) en texte :
   mode (MAN ou AUTO), puissance, ventilation, on/off.
   Trame = [adresse 9] [commande 3] [marqueur 3] [checksum 6] ;
   la commande vaut n10 = 8 + ventilation, n11 = fonction
   (2 x puissance, 3 = ventilation, 7 = mode auto), n12 = flags
   (bit3 = on/off, bit1 = parité paire, bit0 = 1).
   « inconnue » si la trame ne suit pas le protocole MCZ. */
static void outils_mcz_command_text(const char* data, char* out,
                                    unsigned size) {
  int n10 = outils_hex_val((unsigned char)data[9]);
  int n11 = outils_hex_val((unsigned char)data[10]);
  int n12 = outils_hex_val((unsigned char)data[11]);
  char vent_txt[8];
  int vent;

  if (strncmp(data, MCZ_ADDR_HEX, 9) != 0 ||
      strncmp(data + 12, MCZ_MARKER_HEX, 3) != 0) {
    snprintf(out, size, "inconnue");
    return;
  }
  if ((n12 & 0x1) == 0 || (n12 & 0x4) != 0 ||
      (outils_popcount4(n10) + outils_popcount4(n11) + outils_popcount4(n12)) %
              2 !=
          0) {
    snprintf(out, size, "inconnue"); /* flags ou parité invalides */
    return;
  }

  vent = n10 - 8;
  if (vent < 1 || vent > 6) {
    snprintf(out, size, "inconnue"); /* ventilation incohérente */
    return;
  }
  if (vent == 6) {
    strcpy(vent_txt, "auto");
  } else {
    snprintf(vent_txt, sizeof(vent_txt), "%d", vent);
  }

  if (n11 == 0x3) {
    snprintf(out, size, "MAN, ventilation %s", vent_txt);
  } else if (n11 == 0x7) {
    snprintf(out, size, "AUTO, ventilation %s", vent_txt);
  } else if ((n11 & 0x1) == 0 && n11 >= 0x2 && n11 <= 0xA) {
    snprintf(out, size, "MAN, P%d, vent %s, %s", n11 / 2, vent_txt,
             (n12 & 0x8) ? "ON" : "OFF");
  } else {
    snprintf(out, size, "inconnue"); /* fonction inconnue */
  }
}

int pirfc_outils_log_frame(const char* path, const char* frame_hex) {
  static const char hexdigits[] = "0123456789ABCDEF";
  char data[OUTILS_MESSAGES * OUTILS_MSG_DIGITS + 1];
  char commande[64];
  char code[OUTILS_MSG_DIGITS + 1];
  char ts[OUTILS_TS_SIZE];
  int ndigits = 0;
  int i;
  FILE* f;

  if (path == NULL || frame_hex == NULL) {
    return -1;
  }

  /* Trame utile : 21 chiffres hexa (préfixe « 0x » accepté). */
  if (frame_hex[0] == '0' && (frame_hex[1] == 'x' || frame_hex[1] == 'X')) {
    frame_hex += 2;
  }
  while (frame_hex[ndigits] != '\0' &&
         ndigits < OUTILS_MESSAGES * OUTILS_MSG_DIGITS) {
    int v = outils_hex_val((unsigned char)frame_hex[ndigits]);

    if (v < 0) {
      return -1;
    }
    data[ndigits] = hexdigits[v];
    ndigits++;
  }
  if (frame_hex[ndigits] != '\0' ||
      ndigits != OUTILS_MESSAGES * OUTILS_MSG_DIGITS) {
    return -1; /* trame trop longue, trop courte ou non hexa */
  }
  data[ndigits] = '\0';

  /* Données utiles réduites au code de la commande (chiffres 10 à 12
     de la trame : adresse 9 + commande 3 + marqueur 3 + checksum 6),
     puis décodage MCZ du texte de commande. */
  code[0] = data[9];
  code[1] = data[10];
  code[2] = data[11];
  code[3] = '\0';
  outils_mcz_command_text(data, commande, sizeof(commande));

  outils_timestamp(ts, sizeof(ts));

  /* Ajout au journal ; en-tête CSV si le fichier vient d'être créé. */
  f = fopen(path, "a");
  if (f == NULL) {
    return -1;
  }
  if (ftell(f) == 0) {
    fprintf(f, "heure;commande;donnees_utiles\n");
  }
  i = fprintf(f, "%s;%s;%s\n", ts, commande, code);
  if (fclose(f) != 0 || i < 0) {
    return -1;
  }
  return 0;
}

int pirfc_outils_random_frame(char* frame_hex, unsigned size) {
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
