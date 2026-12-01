/**
 * @file mode_web.h
 * @brief Mode 6 : pilotage du poêle depuis la page web via MQTT.
 */
#ifndef MODE_WEB_H
#define MODE_WEB_H

/**
 * @brief Mode 6 : pilotage du poêle depuis la page web via MQTT.
 *
 * Connexion au broker mosquitto local, abonnement aux commandes de la
 * page (pirfc/cmd/#), publication de la température et de l'humidité
 * toutes les WEB_SENSOR_PERIOD_S secondes et de l'état du poêle à
 * chaque commande. Les mesures et l'état sont historisés dans
 * HIST_PATH pour le graphique de la page.
 *
 * Boucle infinie : s'arrête proprement sur SIGINT (Ctrl+C) ou SIGTERM
 * (arrêt du service systemd).
 *
 * @return 0 en cas de succès, -1 si pigpiod ou le broker est
 *         injoignable.
 */
int mode_web(void);

#endif /* MODE_WEB_H */
