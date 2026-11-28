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

#endif /* PIRFC_H */
