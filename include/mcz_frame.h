/**
 * @file mcz_frame.h
 * @brief Génération de trames pour télécommande MCZ (réf. 41451111800,
 *        434,5 MHz).
 *
 * Structure de la trame (21 nibbles = 84 bits) :
 *   [96FB9B813] [n10 n11 n12] [DFB] [checksum 24 bits]
 *    adresse fixe   commande     fixe    XOR linéaire des bits de commande
 */
#ifndef MCZ_FRAME_H
#define MCZ_FRAME_H

#include <stdbool.h>
#include <stdint.h>

#define MCZ_FRAME_HEXLEN 22 /* 21 chiffres hexa + '\0' */

#define MCZ_ADDR_HEX "96FB9B813" /* 9 nibbles : adresse de la paire */
#define MCZ_MARKER_HEX "DFB"     /* 3 nibbles : marqueur fixe */

/**
 * @brief Construit une trame complète à partir du champ commande.
 *
 * @param[in]  fan   Ventilation courante : 1..5, 6 = auto (encode
 *                   n10 = 8 + fan).
 * @param[in]  func  Nibble n11 (fonction, cf. tableaux de la note
 *                   d'analyse).
 * @param[in]  on    true = allumé, false = éteint / commande autre
 *                   que on-off.
 * @param[out] out   Tampon d'au moins MCZ_FRAME_HEXLEN octets.
 * @return 0 en cas de succès, -1 si arguments invalides.
 */
int mcz_build_frame(uint8_t fan, uint8_t func, bool on, char *out);

/**
 * @brief Commande puissance / on / off.
 *
 * @param[in]  fan   Ventilation : 1..5, 6 = auto.
 * @param[in]  power Puissance : 1..5.
 * @param[in]  on    true = allumé, false = éteint.
 * @param[out] out   Tampon d'au moins MCZ_FRAME_HEXLEN octets.
 * @return 0 en cas de succès, -1 si arguments invalides.
 */
int mcz_frame_power(uint8_t fan, uint8_t power, bool on, char *out);

/**
 * @brief Commande ventilation.
 *
 * @param[in]  fan   Ventilation : 1..5, 6 = auto.
 * @param[out] out   Tampon d'au moins MCZ_FRAME_HEXLEN octets.
 * @return 0 en cas de succès, -1 si arguments invalides.
 */
int mcz_frame_fan(uint8_t fan, char *out);

/**
 * @brief Commande de passage en mode auto.
 *
 * @param[in]  fan   Ventilation (0 pour auto, comme la capture).
 * @param[out] out   Tampon d'au moins MCZ_FRAME_HEXLEN octets.
 * @return 0 en cas de succès, -1 si arguments invalides.
 */
int mcz_frame_mode_auto(uint8_t fan, char *out);

/**
 * @brief Champ "Commande" (12 bits) pour une commande puissance.
 *
 * @param[in] on     true = allumé, false = éteint.
 * @param[in] vent    Ventilation : 1..5, 6 = auto.
 * @param[in] power  Puissance : 1..5.
 * @return La commande 12 bits, ou 0 si arguments invalides.
 */
uint16_t mcz_command(bool on, uint8_t vent, uint8_t power);

/**
 * @brief Champ "Commande" (12 bits) pour une commande ventilation.
 *
 * @param[in] vent  Ventilation : 1..5, 6 = auto.
 * @return La commande 12 bits, ou 0 si arguments invalides.
 */
uint16_t mcz_command_fan(uint8_t vent);

/**
 * @brief Champ "Commande" (12 bits) du mode AUTO (et TIMER).
 *
 * @param[in] vent  Ventilation (0 pour auto, comme la capture).
 * @return La commande 12 bits, ou 0 si arguments invalides.
 */
uint16_t mcz_command_mode_auto(uint8_t vent);

/**
 * @brief Champ "Commande" (12 bits) du mode MAN (identique à ON P1).
 *
 * @param[in] vent  Ventilation : 1..5, 6 = auto.
 * @return La commande 12 bits, ou 0 si arguments invalides.
 */
uint16_t mcz_command_mode_man(uint8_t vent);

/**
 * @brief Convertit un champ "Commande" en 3 chiffres hexa.
 *
 * @param[in]  cmd  Commande 12 bits.
 * @param[out] out  Tampon d'au moins 4 octets.
 */
void mcz_command_hex(uint16_t cmd, char *out);

#endif /* MCZ_FRAME_H */
