/**
 * @file config.h
 * @brief Réglages du projet PirfC : matériel, délais, fichiers, topics.
 *
 * Toutes les constantes de réglage sont regroupées ici : un seul
 * endroit à modifier pour changer un GPIO, une cadence ou un chemin
 * de fichier. Les modules n'incluent que les constantes via cet
 * en-tête, jamais de valeurs codées en dur.
 */
#ifndef PIRFC_CONFIG_H
#define PIRFC_CONFIG_H

/* ---- Radio ------------------------------------------------------- */

/* GPIO du test radio et de la télécommande MCZ (numérotation BCM). */
#define TX_GPIO 17 /* broche physique 11, relié à l'émetteur */
#define RX_GPIO 27 /* broche physique 13, relié au récepteur */

/* ---- Délais et durées des modes de test -------------------------- */

#define TX_PERIOD_S 3          /* test radio : pause entre deux émissions */
#define RX_TIMEOUT_MS 2000     /* durée d'une écoute du récepteur */
#define MCZ_RX_TIMEOUT_MS 5000 /* écoute d'une trame MCZ après émission */
#define MCZ_POLL_MS 1000       /* scrutation : pause avant re-test de l'arrêt */

#define MODE_RADIO_S 20       /* mode 1 : durée du test radio */
#define MODE_DHT11_S 20       /* mode 2 : durée de lecture du capteur */
#define MODE_DHT11_PERIOD_S 1 /* mode 2 : pause entre deux mesures */
#define MODE_RX_S 60          /* mode 3 : durée de la réception seule */

/* ---- Trames ------------------------------------------------------- */

/* Longueur d'une trame utile : 7 messages de 12 bits = 21 chiffres. */
#define FRAME_DIGITS 21
#define FRAME_BUF_SIZE (FRAME_DIGITS + 1)

/* ---- Fichiers (relatifs au répertoire d'exécution) ---------------- */

#define LOG_PATH  "trames.log"  /* journal CSV des trames */
#define HIST_PATH "mesures.csv" /* historique du graphique web */
#define HIST_TMP  "mesures.csv.tmp" /* fichier temporaire de la purge */

/* ---- Pilotage web (mode 6) ----------------------------------------- */

#define WEB_SENSOR_PERIOD_S 5 /* cadence des mesures DHT11 publiées */
#define WEB_FAN_AUTO 6        /* ventilation MCZ « auto » */

#define HIST_PERIOD_S 60            /* une ligne d'historique par minute */
#define HIST_KEEP_S (24 * 60 * 60)   /* conservation : dernières 24 h */
#define HIST_PRUNE_S (60 * 60)       /* purge des vieilles lignes : 1/h */

/* ---- Topics MQTT (préfixe défini dans pirfc_mqtt.h) --------------- */

/* Commandes publiées par la page web. */
#define WEB_CMD_MODE  PIRFC_MQTT_PREFIX "cmd/mode"
#define WEB_CMD_POWER PIRFC_MQTT_PREFIX "cmd/power"
#define WEB_CMD_FAN   PIRFC_MQTT_PREFIX "cmd/fan"
#define WEB_CMD_ONOFF PIRFC_MQTT_PREFIX "cmd/onoff"
#define WEB_CMD_FRAME PIRFC_MQTT_PREFIX "cmd/frame"

/* Télémétrie publiée par le programme. */
#define WEB_TELE_TEMP PIRFC_MQTT_PREFIX "tele/temp"
#define WEB_TELE_HUM  PIRFC_MQTT_PREFIX "tele/hum"
#define WEB_TELE_ETAT PIRFC_MQTT_PREFIX "tele/etat"

#endif /* PIRFC_CONFIG_H */
