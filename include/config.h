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

/* ---- Écran OLED SSD1306 128x64 (I2C) ------------------------------ */

#define OLED_I2C_BUS  1    /* bus des broches SDA/SCL : /dev/i2c-1 */
#define OLED_I2C_ADDR 0x3C /* adresse I2C usuelle du module Elegoo */
#define OLED_LINES   8     /* lignes de texte (police 5x8) */
#define OLED_COLS    21    /* caractères par ligne */

/* ---- Prises Chacon (546xx / RSL3660R, code fixe) ------------------ */

#define CHACON_GROUPE 1 /* groupe de la prise (1 = A ... 4 = D) */
#define CHACON_CANAL  1 /* canal de la prise (1 à 4) */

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
#define HIST_PATH "mesures.csv" /* historique du graphique web (24 h) */
#define HIST_TMP  "mesures.csv.tmp" /* fichier temporaire de la purge */
#define ARCHIVE_DIR "archive" /* archives hebdomadaires de l'historique */

/* ---- Mode REGUL : régulation en température ----------------------- */

#define REGUL_TEMP_MIN 19 /* °C : allumage sous ce seuil */
#define REGUL_TEMP_MAX 21 /* °C : extinction au-dessus */
#define REGUL_SEUIL_BAS_MIN   15 /* minutes sous temp_min avant allumage */
#define REGUL_SEUIL_HAUT_MIN  15 /* minutes au-dessus de temp_max avant extinction */
#define REGUL_VERROU_MIN     60 /* minutes sans rallumage après extinction */
#define REGUL_DUREE_MINI_MIN 60 /* minutes de fonctionnement minimales */
#define REGUL_POWER 1 /* puissance d'allumage en régulation */
#define REGUL_FAN   3 /* ventilation d'allumage en régulation */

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
#define WEB_CMD_PRISE PIRFC_MQTT_PREFIX "cmd/prise" /* « groupe canal on|off » */

/* Commandes du mode REGUL : activation et réglages. Les temporisations
   sont exprimées en minutes dans les payloads. */
#define WEB_CMD_REGUL          PIRFC_MQTT_PREFIX "cmd/regul"
#define WEB_CMD_REGUL_TMIN     PIRFC_MQTT_PREFIX "cmd/regul/tmin"
#define WEB_CMD_REGUL_TMAX     PIRFC_MQTT_PREFIX "cmd/regul/tmax"
#define WEB_CMD_REGUL_DELAI_BAS  PIRFC_MQTT_PREFIX "cmd/regul/delai/bas"
#define WEB_CMD_REGUL_DELAI_HAUT PIRFC_MQTT_PREFIX "cmd/regul/delai/haut"
#define WEB_CMD_REGUL_DELAI_VERROU PIRFC_MQTT_PREFIX "cmd/regul/delai/verrou"
#define WEB_CMD_REGUL_DELAI_MINI   PIRFC_MQTT_PREFIX "cmd/regul/delai/mini"

/* Télémétrie publiée par le programme. */
#define WEB_TELE_TEMP  PIRFC_MQTT_PREFIX "tele/temp"
#define WEB_TELE_HUM   PIRFC_MQTT_PREFIX "tele/hum"
#define WEB_TELE_ETAT  PIRFC_MQTT_PREFIX "tele/etat"
#define WEB_TELE_PRISES PIRFC_MQTT_PREFIX "tele/prises" /* état des 16 prises */

#endif /* PIRFC_CONFIG_H */
