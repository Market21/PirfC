/**
 * @file mode_web.c
 * @brief Mode 6 : pilotage du poêle depuis la page web via MQTT.
 *
 * Ce module relie la page web au poêle :
 *   - réception des commandes MQTT (pirfc/cmd/#) : mode AUTO/MANUEL,
 *     puissance, ventilation, ON/OFF et trames brutes ;
 *   - émission radio des trames correspondantes, journalisées dans
 *     LOG_PATH ;
 *   - publication de la télémétrie (température, humidité, état) et
 *     historisation dans HIST_PATH (purge au-delà de 24 h).
 *
 * La boucle s'arrête proprement sur SIGINT (Ctrl+C) ou SIGTERM
 * (arrêt du service systemd) : les connexions pigpiod et mosquitto
 * sont refermées avant de rendre la main.
 */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "config.h"
#include "mcz_frame.h"
#include "mode_web.h"
#include "pirfc.h"
#include "pirfc_mqtt.h"

/* État du poêle publié à la page web. */
typedef struct {
  int mode_auto;  /* 0 = manuel, 1 = auto */
  uint8_t power;  /* puissance : 1..5 */
  uint8_t fan;    /* ventilation : 1..5, WEB_FAN_AUTO = auto */
  int on;         /* 1 = allumé */
  char frame[MCZ_FRAME_HEXLEN]; /* dernière trame émise */
  int temp;       /* dernière température lue, -1 si inconnue */
  int hum;        /* dernière humidité lue, -1 si inconnue */
} web_state_t;

/* Positionné par le gestionnaire d'arrêt : sortie de la boucle web. */
static volatile sig_atomic_t web_stop = 0;

/**
 * @brief Gestionnaire d'arrêt : SIGINT (Ctrl+C) ou SIGTERM (systemd).
 *
 * @param[in] sig  Numéro du signal reçu.
 */
static void web_arret(int sig) {
  (void)sig;
  web_stop = 1;
}

/**
 * @brief Purge l'historique : réécrit le fichier sans les lignes
 *        antérieures à limite (l'en-tête est conservé).
 *
 * @param[in] limite  Horodatage (time_t) au-delà duquel les lignes
 *                    sont conservées.
 */
static void web_hist_purge(time_t limite) {
  char ligne[128];
  FILE* in = fopen(HIST_PATH, "r");
  FILE* out;
  int premiere = 1; /* l'en-tête CSV est toujours conservé */

  if (in == NULL) {
    return; /* rien à purger */
  }
  out = fopen(HIST_TMP, "w");
  if (out == NULL) {
    fclose(in);
    return;
  }
  while (fgets(ligne, sizeof(ligne), in) != NULL) {
    if (premiere || strtol(ligne, NULL, 10) >= (long)limite) {
      fputs(ligne, out);
    }
    premiere = 0;
  }
  fclose(in);
  if (fclose(out) == 0) {
    remove(HIST_PATH);
    rename(HIST_TMP, HIST_PATH);
  }
}

/**
 * @brief Ajoute une ligne à l'historique des mesures (HIST_PATH).
 *
 * Une ligne par appel, au format CSV :
 *   epoch;temp;hum;puissance;ventilation
 * La puissance et la ventilation valent 0 si le poêle est éteint.
 * Les champs temp/hum sont vides tant qu'aucune lecture n'a réussi.
 * Les lignes de plus de 24 h sont purgées une fois par heure.
 *
 * Appelé à chaque cadence HIST_PERIOD_S et à chaque changement d'état.
 *
 * @param[in] st  État courant (température/humidité incluses).
 */
static void web_historise(const web_state_t* st) {
  static time_t derniere_purge = 0;
  char t[12] = "";
  char h[12] = "";
  FILE* f;
  time_t now = time(NULL);

  if (now - derniere_purge >= HIST_PRUNE_S) {
    web_hist_purge(now - HIST_KEEP_S);
    derniere_purge = now;
  }

  if (st->temp >= 0) {
    snprintf(t, sizeof(t), "%d", st->temp);
  }
  if (st->hum >= 0) {
    snprintf(h, sizeof(h), "%d", st->hum);
  }

  f = fopen(HIST_PATH, "a");
  if (f == NULL) {
    fprintf(stderr, "Historisation impossible dans %s\n", HIST_PATH);
    return;
  }
  if (ftell(f) == 0) {
    fprintf(f, "epoch;temp;hum;puissance;ventilation\n");
  }
  fprintf(f, "%ld;%s;%s;%u;%u\n", (long)now, t, h,
          st->on ? (unsigned)st->power : 0,
          st->on ? (unsigned)st->fan : 0);
  fclose(f);
}

/**
 * @brief Publie l'état du poêle sur le topic d'état (message retenu).
 *
 * Format JSON, lu par la page web :
 *   {"mode":"man","power":3,"fan":2,"on":true,"frame":"96FB..."}
 *
 * @param[in] st  État courant à publier.
 */
static void web_pub_etat(const web_state_t* st) {
  char payload[160];

  snprintf(payload, sizeof(payload),
           "{\"mode\":\"%s\",\"power\":%u,\"fan\":%u,\"on\":%s,"
           "\"frame\":\"%s\"}",
           st->mode_auto ? "auto" : "man", (unsigned)st->power,
           (unsigned)st->fan, st->on ? "true" : "false", st->frame);
  if (pirfc_mqtt_publish(WEB_TELE_ETAT, payload, 1) != 0) {
    fprintf(stderr, "Publication de l'état impossible.\n");
  }
}

/**
 * @brief Émet une trame radio puis met à jour l'état publié.
 *
 * La trame est émise sur TX_GPIO, journalisée dans LOG_PATH, gardée
 * comme dernière trame émise, puis l'état est republié à la page.
 *
 * @param[in,out] st     État mis à jour (dernière trame).
 * @param[in]     frame   Trame utile (21 chiffres hexa).
 * @return 0 en cas de succès, -1 en cas d'échec de l'émission.
 */
static int web_envoi(web_state_t* st, const char* frame) {
  printf("Trame émise : %s\n", frame);
  fflush(stdout);

  if (pirfc_signal_send(TX_GPIO, frame) != 0) {
    fprintf(stderr, "Émission impossible (pigpiod ? format ?)\n");
    return -1;
  }
  if (pirfc_outils_log_frame(LOG_PATH, frame) != 0) {
    fprintf(stderr, "Journalisation impossible dans %s\n", LOG_PATH);
  }
  strncpy(st->frame, frame, sizeof(st->frame) - 1);
  st->frame[sizeof(st->frame) - 1] = '\0';
  web_pub_etat(st);
  return 0;
}

/**
 * @brief Change le mode : AUTO (régulation par le poêle) ou
 *        MANUEL (allumage avec les réglages courants).
 *
 * @param[in,out] st      État mis à jour.
 * @param[in]     payload "auto" ou "man".
 */
static void web_cmd_mode(web_state_t* st, const char* payload) {
  char frame[MCZ_FRAME_HEXLEN];

  if (strcmp(payload, "auto") == 0 && mcz_frame_mode_auto(0, frame) == 0) {
    printf("Commande web : mode AUTO.\n");
    st->mode_auto = 1;
    web_envoi(st, frame);
    web_historise(st);
  } else if (strcmp(payload, "man") == 0 &&
             mcz_frame_power(st->fan, st->power, true, frame) == 0) {
    printf("Commande web : mode MAN (ON, P%u, vent %u).\n",
           (unsigned)st->power, (unsigned)st->fan);
    st->mode_auto = 0;
    st->on = 1;
    web_envoi(st, frame);
    web_historise(st);
  } else {
    fprintf(stderr, "Commande web mode invalide : %s\n", payload);
  }
}

/**
 * @brief Met à jour la puissance ou la ventilation (sans émission).
 *
 * Les valeurs seront appliquées à la prochaine commande ON/OFF ou au
 * passage en mode MANUEL. Payload accepté : "1".."5", ou "auto" pour
 * la ventilation.
 *
 * @param[in,out] st      État mis à jour.
 * @param[in]     topic   WEB_CMD_POWER ou WEB_CMD_FAN.
 * @param[in]     payload Valeur reçue de la page.
 */
static void web_cmd_reglage(web_state_t* st, const char* topic,
                            const char* payload) {
  long v = strtol(payload, NULL, 10);
  int est_vent = (strcmp(topic, WEB_CMD_FAN) == 0);
  const char* nom = est_vent ? "ventilation" : "puissance";

  if (est_vent && strcmp(payload, "auto") == 0) {
    st->fan = WEB_FAN_AUTO;
    printf("Commande web : ventilation auto.\n");
  } else if (v >= 1 && v <= 5) {
    if (est_vent) {
      st->fan = (uint8_t)v;
    } else {
      st->power = (uint8_t)v;
    }
    printf("Commande web : %s %ld.\n", nom, v);
  } else {
    fprintf(stderr, "Commande web %s invalide : %s\n", nom, payload);
    return;
  }
  web_pub_etat(st);
  web_historise(st);
}

/**
 * @brief Commande ON/OFF : émet la trame puissance avec les réglages
 *        définis (et repasse en mode manuel).
 *
 * @param[in,out] st      État mis à jour.
 * @param[in]     payload "on" ou "off".
 */
static void web_cmd_onoff(web_state_t* st, const char* payload) {
  char frame[MCZ_FRAME_HEXLEN];
  bool on = strcmp(payload, "on") == 0;

  if ((on || strcmp(payload, "off") == 0) &&
      mcz_frame_power(st->fan, st->power, on, frame) == 0) {
    printf("Commande web : %s (P%u, vent %u).\n", on ? "ON" : "OFF",
           (unsigned)st->power, (unsigned)st->fan);
    st->on = on ? 1 : 0;
    st->mode_auto = 0;
    web_envoi(st, frame);
    web_historise(st);
  } else {
    fprintf(stderr, "Commande web on/off invalide : %s\n", payload);
  }
}

/**
 * @brief Traite une commande reçue de la page web (callback MQTT).
 *
 * Répartit vers le traitement du topic (mode, réglages, ON/OFF,
 * trame brute). Les commandes invalides sont ignorées avec un
 * message d'erreur.
 *
 * @param[in] topic    Topic complet du message.
 * @param[in] payload  Payload du message (terminé par '\0').
 * @param[in] user      État du poêle (web_state_t*).
 */
static void web_cmd(const char* topic, const char* payload, void* user) {
  web_state_t* st = user;

  if (strcmp(topic, WEB_CMD_MODE) == 0) {
    web_cmd_mode(st, payload);
  } else if (strcmp(topic, WEB_CMD_POWER) == 0 ||
             strcmp(topic, WEB_CMD_FAN) == 0) {
    web_cmd_reglage(st, topic, payload);
  } else if (strcmp(topic, WEB_CMD_ONOFF) == 0) {
    web_cmd_onoff(st, payload);
  } else if (strcmp(topic, WEB_CMD_FRAME) == 0) {
    printf("Commande web : trame brute.\n");
    if (web_envoi(st, payload) != 0) {
      fprintf(stderr, "Trame brute rejetée : %s\n", payload);
    }
  } else {
    fprintf(stderr, "Commande web inconnue : %s\n", topic);
  }
  fflush(stdout);
}

/**
 * @brief Publie une mesure DHT11 sur ses deux topics (message retenu).
 *
 * @param[in] temp  Température en degrés Celsius.
 * @param[in] hum   Humidité relative en pourcentage.
 */
static void web_pub_mesures(int temp, int hum) {
  char valeur[8];

  snprintf(valeur, sizeof(valeur), "%d", temp);
  pirfc_mqtt_publish(WEB_TELE_TEMP, valeur, 1);
  snprintf(valeur, sizeof(valeur), "%d", hum);
  pirfc_mqtt_publish(WEB_TELE_HUM, valeur, 1);
}

int mode_web(void) {
  web_state_t st = {0, 1, 1, 0, "", -1, -1}; /* manuel, P1, vent 1, off */
  time_t next_measure = time(NULL);
  time_t next_hist = time(NULL); /* première ligne dès le départ */
  struct sigaction arret;
  int was_connected = 0;

  printf("Pilotage web : broker MQTT %s:%d, mesures DHT11 toutes les "
         "%d s.\n",
         PIRFC_MQTT_HOST, PIRFC_MQTT_PORT, WEB_SENSOR_PERIOD_S);
  printf("Page web : http://<ip-du-pi>:8080\n");
  fflush(stdout);

  if (pirfc_dht11_init() != 0) {
    fprintf(stderr,
            "Erreur : impossible de contacter pigpiod.\n"
            "Vérifiez qu'il est actif : sudo systemctl status pigpiod\n");
    return -1;
  }
  if (pirfc_mqtt_init(NULL, 0, web_cmd, &st) != 0) {
    fprintf(stderr, "Erreur : impossible de contacter mosquitto.\n");
    pirfc_dht11_cleanup();
    return -1;
  }

  /* Arrêt propre : Ctrl+C (console) ou systemctl stop (service). */
  memset(&arret, 0, sizeof(arret));
  arret.sa_handler = web_arret;
  sigaction(SIGINT, &arret, NULL);
  sigaction(SIGTERM, &arret, NULL);

  while (!web_stop) {
    pirfc_mqtt_loop(200);

    /* Connexion (re)établie : republier l'état pour la page. */
    if (!was_connected && pirfc_mqtt_connected()) {
      web_pub_etat(&st);
    }
    was_connected = pirfc_mqtt_connected();

    if (time(NULL) >= next_measure) {
      int temp = 0;
      int hum = 0;

      next_measure = time(NULL) + WEB_SENSOR_PERIOD_S;
      if (pirfc_dht11_read(&temp, &hum) == 0) {
        st.temp = temp;
        st.hum = hum;
        web_pub_mesures(temp, hum);
        printf("Température : %d °C   Humidité : %d %%\n", temp, hum);
      } else {
        printf("Lecture DHT11 échouée, nouvel essai dans %d s.\n",
               WEB_SENSOR_PERIOD_S);
      }
      fflush(stdout);
    }

    /* Ligne périodique de l'historique (température + état courant). */
    if (time(NULL) >= next_hist) {
      next_hist = time(NULL) + HIST_PERIOD_S;
      web_historise(&st);
    }
  }

  pirfc_mqtt_cleanup();
  pirfc_dht11_cleanup();
  pirfc_signal_cleanup();
  printf("Pilotage web terminé.\n");
  return 0;
}
