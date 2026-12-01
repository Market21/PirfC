/*
 * Génération de trames pour télécommande MCZ (réf. 41451111800, 434,5 MHz)
 *
 * Structure de la trame (21 nibbles = 84 bits) :
 *   [96FB9B813] [n10 n11 n12] [DFB] [checksum 24 bits]
 *    adresse fixe   commande     fixe    XOR linéaire (LFSR) des bits de
 * commande
 *
 * Champ commande (12 bits) :
 *   n10 = 8 + ventilation (1..5, 6 = auto) - identique pour toutes les
 * commandes n11 = fonction / valeur :
 *         - puissance (on, off, p+/-) : 2 * P  (P = 1..5)
 *         - commande ventilation      : 3
 *         - mode AUTO et TIMER         : 7 (meme trame pour les deux)
 *         - mode MAN                   : trame identique a ON P1 (allumage a
 * P1) n12 = bit3 = on(1)/off(0) ; bit1 = parité (nb pair de bits a 1 sur les 12
 * bits) ; bit0 = 1 ; bit2 = 0. bit3 = 0 pour les commandes vent et mode auto.
 *
 * Vérifié : les 24 trames capturées (3 séries : vent auto, vent 1, vent 2)
 * sont reproduites exactement, modes inclus.
 * Sortie : chaine hexadécimale de 21 caractères (identique aux captures).
 * NB : l'encodage radio (timings OOK) reste à caractériser ; cette chaine
 *      représente la charge utile logique, pas les impulsions RF.
 *
 * Compilation du self-test : gcc -DMCZ_SELFTEST mcz_frame.c -o mcz_test
 */

#include "mcz_frame.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Poids du checksum 24 bits, un par bit de commande (bit 0 = MSB de n10).
 * Bits 9 a 11 : poids nul dans toutes les captures connues. */
static const uint32_t mcz_ck_weight[12] = {
    0xE43999u, 0x0D84C2u, 0x06A660u, 0x030732u, 0x01839Au, 0x44A548u,
    0x660622u, 0x330312u, 0x19818Au, 0x000000u, 0x000000u, 0x000000u};

static unsigned mcz_popcount4(uint8_t nib) {
  unsigned n = 0;
  nib &= 0x0Fu;
  while (nib) {
    n += nib & 1u;
    nib >>= 1;
  }
  return n;
}

/* Checksum 24 bits : XOR des poids des bits a 1 de la commande */
static uint32_t mcz_checksum(uint16_t cmd) {
  uint32_t ck = 0;
  for (int i = 0; i < 12; i++)
    if ((cmd >> (11 - i)) & 1u) ck ^= mcz_ck_weight[i];
  return ck & 0xFFFFFFu;
}

/* Nibble de flags n12 : bit3 = on/off, bit1 = parité, bit0 = 1 */
static uint8_t mcz_flags_nibble(uint8_t n10, uint8_t n11, bool on) {
  unsigned pop = mcz_popcount4(n10) + mcz_popcount4(n11) + (on ? 1u : 0u) + 1u;
  uint8_t b1 = (uint8_t)(pop & 1u);
  return (uint8_t)((on ? 0x8u : 0x0u) | (b1 << 1) | 0x1u);
}

/*
 * Construction d'une trame.
 *   fan  : ventilation courante 1..5, 6 = auto (encode n10 = 8 + fan)
 *   func : nibble n11 (fonction, cf. tableaux de la note d'analyse)
 *   on   : true = allumé, false = éteint / commande autre que on-off
 *   out  : buffer d'au moins MCZ_FRAME_HEXLEN octets
 * Retour : 0 = ok, -1 = arguments invalides.
 */
int mcz_build_frame(uint8_t fan, uint8_t func, bool on, char* out) {
  if (out == NULL) return -1;
  if (fan < 1u || fan > 6u) return -1;

  uint8_t n10 = (uint8_t)(8u + fan);
  uint8_t n11 = func & 0x0Fu;
  uint8_t n12 = mcz_flags_nibble(n10, n11, on);
  uint16_t cmd = (uint16_t)((n10 << 8) | (n11 << 4) | n12);
  uint32_t ck = mcz_checksum(cmd);

  /* assemblage : adresse (9) + n10 + n11 + n12 + marqueur (3) + checksum (6) */
  const char hex[] = "0123456789ABCDEF";
  int p = 0;
  for (const char* s = MCZ_ADDR_HEX; *s; s++) out[p++] = *s;
  out[p++] = hex[n10 & 0xF];
  out[p++] = hex[n11 & 0xF];
  out[p++] = hex[n12 & 0xF];
  for (const char* s = MCZ_MARKER_HEX; *s; s++) out[p++] = *s;
  for (int i = 5; i >= 0; i--) out[p++] = hex[(ck >> (4 * i)) & 0xF];
  out[p] = '\0';
  return 0;
}

/* Commande puissance / on / off : power = 1..5 */
int mcz_frame_power(uint8_t fan, uint8_t power, bool on, char* out) {
  if (power < 1u || power > 5u) return -1;
  return mcz_build_frame(fan, (uint8_t)(2u * power), on, out);
}

/* Commande ventilation : fan = 1..5 ou 6 (auto) */
int mcz_frame_fan(uint8_t fan, char* out) {
  return mcz_build_frame(fan, 0x3u, false, out);
}

/* Commande passage en mode auto (capturée avec ventilation en auto) */
int mcz_frame_mode_auto(uint8_t fan, char* out) {
  if (fan == 0u) fan = 6u;
  return mcz_build_frame(fan, 0x7u, false, out);
}

/*
 * --------------------------------------------------------------------
 * Construction du champ "Commande" seul (12 bits = 3 nibbles)
 * Entrées : on/off, ventilation, puissance - ou un mode.
 */

/* Commande puissance : on/off au niveau P avec ventilation vent.
 * vent = 1..5 ou 6 (auto), power = 1..5.
 * Retour : commande 12 bits, ou 0 si arguments invalides. */
uint16_t mcz_command(bool on, uint8_t vent, uint8_t power) {
  if (vent < 1u || vent > 6u || power < 1u || power > 5u) return 0u;
  uint8_t n10 = (uint8_t)(8u + vent);
  uint8_t n11 = (uint8_t)(2u * power);
  uint8_t n12 = mcz_flags_nibble(n10, n11, on);
  return (uint16_t)((n10 << 8) | (n11 << 4) | n12);
}

/* Commande ventilation : vent = 1..5 ou 6 (auto) */
uint16_t mcz_command_fan(uint8_t vent) {
  if (vent < 1u || vent > 6u) return 0u;
  uint8_t n10 = (uint8_t)(8u + vent);
  uint8_t n12 = mcz_flags_nibble(n10, 0x3u, false);
  return (uint16_t)((n10 << 8) | (0x3u << 4) | n12);
}

/* Mode AUTO (et TIMER : meme trame) : n11 = 7, bit on/off = 0 */
uint16_t mcz_command_mode_auto(uint8_t vent) {
  if (vent == 0u) vent = 6u;
  if (vent < 1u || vent > 6u) return 0u;
  uint8_t n10 = (uint8_t)(8u + vent);
  uint8_t n12 = mcz_flags_nibble(n10, 0x7u, false);
  return (uint16_t)((n10 << 8) | (0x7u << 4) | n12);
}

/* Mode MAN : trame identique a ON P1 (allumage au niveau 1) */
uint16_t mcz_command_mode_man(uint8_t vent) {
  return mcz_command(true, vent, 1u);
}

/* Commande -> chaine hexadecimale 3 caracteres ("EAB"), out >= 4 octets */
void mcz_command_hex(uint16_t cmd, char* out) {
  const char hex[] = "0123456789ABCDEF";
  out[0] = hex[(cmd >> 8) & 0xF];
  out[1] = hex[(cmd >> 4) & 0xF];
  out[2] = hex[cmd & 0xF];
  out[3] = '\0';
}

/* ------------------------------------------------------------------ */
/* Self-test : reproduit les 20 trames capturées                       */
#ifdef MCZ_SELFTEST
#include <stdio.h>
#include <string.h>

int main(void) {
  struct {
    const char* name;
    uint8_t fan;
    uint8_t func;
    bool on;
    const char* expect;
  } t[] = {
      {"on P5", 6, 0xA, true, "96FB9B813EABDFB911F09"},
      {"P4", 6, 0x8, true, "96FB9B813E89DFBF7192B"},
      {"P3", 6, 0x6, true, "96FB9B813E6BDFBD439DB"},
      {"P2", 6, 0x4, true, "96FB9B813E49DFBB23FF9"},
      {"P1", 6, 0x2, true, "96FB9B813E29DFB909C93"},
      {"off P1/P2", 6, 0x2, false, "96FB9B813E23DFB891D19"},
      {"off P5", 6, 0xA, false, "96FB9B813EA1DFB889E83"},
      {"mode auto", 6, 0x7, false, "96FB9B813E73DFBFEBB43"},
      {"on p2 (vent1)", 1, 0x4, true, "96FB9B81394BDFBBA1A69"},
      {"off p2", 1, 0x4, false, "96FB9B813941DFBA39BE3"},
      {"on p3", 1, 0x6, true, "96FB9B813969DFBDC1C4B"},
      {"off p3", 1, 0x6, false, "96FB9B813963DFBC59DC1"},
      {"on p4", 1, 0x8, true, "96FB9B81398BDFBFF3CBB"},
      {"off p4", 1, 0x8, false, "96FB9B813981DFBE6BD31"},
      {"vent1", 1, 0x3, false, "96FB9B813933DFBB23B9B"},
      {"vent2", 2, 0x3, false, "96FB9B813A33DFBB79AC9"},
      {"vent3", 3, 0x3, false, "96FB9B813B31DFBB49DFB"},
      {"vent4", 4, 0x3, false, "96FB9B813C33DFBBCB86B"},
      {"vent5", 5, 0x3, false, "96FB9B813D31DFBBFBF59"},
      {"vent auto", 6, 0x3, false, "96FB9B813E31DFBBA1E0B"},
      {"p4 vent2", 2, 0x8, true, "96FB9B813A8BDFBFA9DE9"},
      {"p3 vent2", 2, 0x6, true, "96FB9B813A69DFBD9BD19"},
      {"p2 vent2", 2, 0x4, true, "96FB9B813A4BDFBBFBB3B"},
      {"p1 vent2", 2, 0x2, true, "96FB9B813A2BDFB9D1851"},
  };
  int fail = 0;
  char buf[MCZ_FRAME_HEXLEN];
  for (size_t i = 0; i < sizeof(t) / sizeof(t[0]); i++) {
    if (mcz_build_frame(t[i].fan, t[i].func, t[i].on, buf) != 0 ||
        strcmp(buf, t[i].expect) != 0) {
      printf("ECHEC %-16s obtenu=%s attendu=%s\n", t[i].name, buf, t[i].expect);
      fail++;
    }
  }
  /* verification du champ Commande seul */
  if (mcz_command(true, 6, 1) != 0xE29u ||  /* mode MAN / ON P1 vent auto */
      mcz_command(false, 6, 5) != 0xEA1u || /* off P5 vent auto */
      mcz_command(true, 2, 3) != 0xA69u ||  /* P3 vent2 */
      mcz_command_fan(3) != 0xB31u || mcz_command_fan(6) != 0xE31u ||
      mcz_command_mode_auto(6) != 0xE73u || /* mode AUTO et TIMER */
      mcz_command_mode_man(6) != 0xE29u) {
    printf("ECHEC construction du champ Commande\n");
    fail++;
  }
  if (mcz_build_frame(0, 2, true, buf) == 0 ||
      mcz_build_frame(7, 2, true, buf) == 0) {
    printf("ECHEC validation des arguments\n");
    fail++;
  }
  printf(
      fail == 0 ? "OK : 24/24 trames reproduites\n" : "ECHEC : %d erreur(s)\n",
      fail);
  return fail == 0 ? 0 : 1;
}
#endif /* MCZ_SELFTEST */