/**
 * @file modes_test.h
 * @brief Modes de test interactifs du menu PirfC (modes 1 à 5).
 */
#ifndef MODES_TEST_H
#define MODES_TEST_H

/**
 * @brief Mode 1 : test radio émission/réception de trames aléatoires.
 *
 * @return 0 en cas de succès, -1 en cas d'erreur système (tube, fork).
 */
int mode_radio(void);

/**
 * @brief Mode 2 : lecture du DHT11 (température / humidité).
 *
 * @return 0 en cas de succès, -1 si pigpiod est injoignable.
 */
int mode_dht11(void);

/**
 * @brief Mode 3 : réception seule, affichage et journalisation.
 *
 * @return 0 en cas de succès, -1 en cas d'erreur.
 */
int mode_reception(void);

/**
 * @brief Mode 4 : purge du journal des trames (LOG_PATH).
 *
 * @return 0 en cas de succès, -1 si le fichier n'existe pas ou
 *         ne peut pas être supprimé.
 */
int mode_purge(void);

/**
 * @brief Mode 5 : sous-menu de test d'émission de trames MCZ.
 *
 * Lance un processus scrutateur de la réception puis propose le
 * pilotage (MAN/AUTO) et les commandes puissance/ventilation/ON/OFF.
 */
void menu_mcz(void);

#endif /* MODES_TEST_H */
