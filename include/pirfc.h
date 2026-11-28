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
 * @brief Reçoit une trame radio Manchester sur le GPIO donné.
 *
 * Écoute le GPIO relié à un récepteur OOK 433 MHz et attend une trame
 * conforme au protocole décrit pour pirfc_signal_send (séparateur de
 * 9 zéros, sync 011, 7 messages de 12 bits Manchester, demi-bit de
 * 415 µs). La première répétition valide suffit.
 *
 * La fonction bloque jusqu'à ce qu'une trame valide soit décodée ou
 * que le délai expire. Les mesures sont captées par fenêtres de
 * 250 ms ; prévoir un délai d'au moins 500 ms pour laisser plusieurs
 * chances à l'émission (5 répétitions, ~82 ms chacune).
 *
 * Exemple :
 *   char frame[22];
 *   if (pirfc_signal_receive(27, frame, sizeof(frame), 5000) == 0) {
 *       printf("Trame reçue : %s\n", frame);
 *   }
 *
 * @param[in]  gpio         Numéro BCM du GPIO relié au récepteur.
 * @param[out] frame_hex    Tampon de sortie : trame hexa (21 chiffres).
 * @param[in]  size         Taille du tampon (au moins 22 octets).
 * @param[in]  timeout_ms   Délai d'écoute maximal en millisecondes.
 * @return 0 en cas de succès (frame_hex rempli), -1 en cas d'erreur
 *         (pigpiod injoignable) ou de délai expiré sans trame valide.
 */
int pirfc_signal_receive(int gpio, char *frame_hex, unsigned size,
                         unsigned timeout_ms);

/* ---------------------------------------------------------------- */
/* Outils : journalisation des trames reçues                        */
/* ---------------------------------------------------------------- */

/**
 * @brief Enregistre une trame reçue dans un journal CSV horodaté.
 *
 * Ajoute au fichier une ligne contenant :
 *   - l'horodatage local (AAAA-MM-JJ HH:MM:SS.mmm) ;
 *   - la trame brute : les 7 messages × 24 bits Manchester tels
 *     qu'ils sont émis sur l'air (42 chiffres hexa, les syncs 011
 *     ne sont pas comprises) ;
 *   - les données utiles : 7 messages × 12 bits (21 chiffres hexa).
 *
 * Format d'une ligne :
 *   horodatage,trame_brute,donnees_utiles
 *   2026-11-28 22:14:03.123,34D2...,ABC123DEF456789012345
 *
 * Le fichier est créé avec une ligne d'en-tête s'il n'existe pas,
 * puis complété à chaque appel. Le décodage de la trame brute est
 * déterministe : il est reconstruit à partir des données utiles
 * (Manchester IEEE 802.3, identique à l'émission).
 *
 * @param[in] path       Chemin du journal (ex. "trames.log").
 * @param[in] frame_hex   Trame utile reçue (21 chiffres hexa, sortie
 *                        de pirfc_signal_receive).
 * @return 0 en cas de succès, -1 en cas d'erreur (trame mal formée,
 *         fichier inaccessible, échec d'écriture).
 */
int pirfc_outils_log_frame(const char *path, const char *frame_hex);

/**
 * @brief Génère une trame utile aléatoire (21 chiffres hexa).
 *
 * Les 84 bits utiles sont tirés au hasard (rand(), initialisé à la
 * première invocation). Le résultat est directement utilisable avec
 * pirfc_signal_send.
 *
 * @param[out] frame_hex  Tampon de sortie (au moins 22 octets).
 * @param[in]  size        Taille du tampon.
 * @return 0 en cas de succès, -1 si le tampon est trop petit.
 */
int pirfc_outils_random_frame(char *frame_hex, unsigned size);

/**
 * @brief Termine l'accès à pigpiod pour l'émission radio.
 */
void pirfc_signal_cleanup(void);

#endif /* PIRFC_H */
