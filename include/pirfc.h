/**
 * @file pirfc.h
 * @brief En-tête principal du projet PirfC
 */
#ifndef PIRFC_H
#define PIRFC_H

#define PIRFC_NAME    "PirfC"
#define PIRFC_VERSION "0.1.0"

/**
 * @brief Lit le modèle de la carte (ex. "Raspberry Pi Model B Rev 2").
 *
 * @param[out] buf   Tampon de sortie.
 * @param[in]  size  Taille du tampon.
 * @return 0 en cas de succès, -1 si le fichier n'existe pas ou erreur de lecture.
 */
int pirfc_get_board_model(char *buf, unsigned size);

/* ---------------------------------------------------------------- */
/* DHT11 : capteur de température / humidité sur GPIO 4              */
/* ---------------------------------------------------------------- */

/**
 * @brief Initialise l'accès au DHT11 : connexion au daemon pigpiod et
 *        configuration de la broche GPIO 4 en entrée.
 *
 * Nécessite le daemon pigpiod actif sur le Pi :
 *   sudo systemctl enable --now pigpiod
 *
 * @return 0 en cas de succès, -1 si pigpiod est injoignable.
 */
int pirfc_dht11_init(void);

/**
 * @brief Termine l'accès au DHT11 (déconnexion de pigpiod).
 */
void pirfc_dht11_cleanup(void);

/**
 * @brief Lit une mesure du DHT11 (une lecture au plus toutes les 2 s).
 *
 * Le protocole du DHT11 impose une pause d'au moins 1 s entre deux
 * mesures ; une trame invalide (capteur absent, parasite, checksum
 * incorrect) renvoie -1.
 *
 * @param[out] temp  Température en degrés Celsius (précision : 1 °C).
 * @param[out] hum   Humidité relative en pourcentage (précision : 1 %).
 * @return 0 en cas de succès, -1 en cas d'échec de la lecture.
 */
int pirfc_dht11_read(int *temp, int *hum);

/* ---------------------------------------------------------------- */
/* Émission radio : trame encodée en Manchester                      */
/* ---------------------------------------------------------------- */

/**
 * @brief Émet une trame radio encodée en Manchester sur le GPIO donné.
 *
 * La trame hexa contient 7 messages de 12 bits utiles, soit 21 chiffres
 * hexa (préfixe « 0x » accepté, bits de poids fort en premier). Chaque
 * message est précédé de la synchronisation 011 et encodé en Manchester
 * (convention IEEE 802.3 : 1 = haut puis bas, 0 = bas puis haut) au
 * rythme d'un demi-bit de 415 µs. La trame complète est émise 5 fois,
 * les répétitions étant séparées par 9 bits à 0.
 *
 * Nécessite le daemon pigpiod actif (comme le DHT11). L'émission est
 * pilotée par une onde matérielle pigpio : le timing est exact même sur
 * l'ARMv6. La fonction bloque pendant toute l'émission (~0,41 s).
 *
 * Exemple : pirfc_signal_send(17, "ABC123DEF456789012345")
 *
 * @param[in] gpio        Numéro BCM du GPIO relié à l'émetteur.
 * @param[in] frame_hex    Trame au format hexa (21 chiffres).
 * @return 0 en cas de succès, -1 en cas d'erreur (format invalide,
 *         pigpiod injoignable, échec de l'onde).
 */
int pirfc_signal_send(int gpio, const char *frame_hex);

/**
 * @brief Termine l'accès à pigpiod pour l'émission radio.
 */
void pirfc_signal_cleanup(void);

#endif /* PIRFC_H */
