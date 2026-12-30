/**
 * @file oled.h
 * @brief API de l'écran OLED SSD1306 128x64 (I2C, broches SDA/SCL).
 */
#ifndef PIRFC_OLED_H
#define PIRFC_OLED_H

/* ---------------------------------------------------------------- */
/* Écran OLED SSD1306 128x64 sur le bus I2C du Raspberry Pi          */
/* ---------------------------------------------------------------- */

/**
 * @brief Initialise l'écran : connexion au daemon pigpiod, ouverture du
 *        bus I2C OLED_I2C_BUS à l'adresse OLED_I2C_ADDR, séquence de
 *        configuration du contrôleur puis effacement de l'écran.
 *
 * Nécessite le daemon pigpiod actif (comme le DHT11) et l'écran câblé
 * sur les broches SDA/SCL. Si l'écran est absent ou à une autre
 * adresse, la fonction échoue proprement : l'appelant peut continuer
 * sans affichage.
 *
 * @return 0 en cas de succès, -1 si pigpiod est injoignable ou que
 *         l'écran ne répond pas sur le bus.
 */
int pirfc_oled_init(void);

/**
 * @brief Éteint l'écran et libère l'accès (bus I2C, pigpiod).
 */
void pirfc_oled_cleanup(void);

/**
 * @brief Efface tout l'écran.
 *
 * @return 0 en cas de succès, -1 si l'écran n'est pas initialisé.
 */
int pirfc_oled_clear(void);

/**
 * @brief Affiche un texte formaté sur une des lignes de l'écran.
 *
 * L'écran offre OLED_LINES lignes de OLED_COLS caractères (police
 * fixe de 5x8 pixels) : ligne 0 en haut, ligne 7 en bas. Le texte est
 * affiché depuis le début de la ligne demandée et le reste de la
 * ligne est effacé ; les autres lignes ne sont pas modifiées.
 *
 * Le format est celui de printf. Les caractères accentués (plusieurs
 * octets en UTF-8) ne sont pas affichés ; le symbole « ° » est
 * reconnu. Exemple :
 *   pirfc_oled_printf(2, "Temp : %d °C", temp);
 *
 * @param[in] line  Numéro de ligne (0 à OLED_LINES - 1).
 * @param[in] fmt   Format printf, puis les arguments correspondants.
 * @return 0 en cas de succès, -1 si l'écran n'est pas initialisé, si
 *         la ligne est hors bornes ou si l'écriture I2C échoue.
 */
int pirfc_oled_printf(unsigned line, const char *fmt, ...);

#endif /* PIRFC_OLED_H */
