/**
 * @file mqtt.c
 * @brief Client MQTT du projet PirfC : pont entre la page web et le
 *        programme (via le broker mosquitto local).
 *
 * Implémentation minimale de libmosquitto :
 *   - abonnement à pirfc/cmd/# dès la connexion ;
 *   - reconnexion automatique dans pirfc_mqtt_loop() ;
 *   - recopie des payloads reçus (terminés par '\0') avant de
 *     appeler la fonction de commande.
 */
#include <mosquitto.h>
#include <stdio.h>
#include <string.h>

#include "pirfc_mqtt.h"

#define MQTT_CMD_FILTER PIRFC_MQTT_PREFIX "cmd/#" /* abonnement */
#define MQTT_KEEPALIVE_S 30

static struct mosquitto* g_mosq = NULL;  /* client libmosquitto */
static pirfc_mqtt_cmd_fn g_cmd = NULL;  /* fonction de commande */
static void* g_user = NULL;             /* pointeur utilisateur */
static volatile int g_connected = 0;     /* état de la connexion */

/* Connexion établie : s'abonner aux commandes de la page web. */
static void mqtt_on_connect(struct mosquitto* mosq, void* obj, int rc) {
  (void)mosq;
  (void)obj;
  if (rc == 0) {
    g_connected = 1;
    if (mosquitto_subscribe(mosq, NULL, MQTT_CMD_FILTER, 1) ==
        MOSQ_ERR_SUCCESS) {
      printf("MQTT : connecté au broker, abonnement %s.\n",
             MQTT_CMD_FILTER);
    } else {
      fprintf(stderr, "MQTT : abonnement %s impossible.\n",
              MQTT_CMD_FILTER);
    }
    fflush(stdout);
  } else {
    fprintf(stderr, "MQTT : connexion refusée par le broker (code %d).\n",
            rc);
  }
}

/* Connexion perdue : pirfc_mqtt_loop() retentera. */
static void mqtt_on_disconnect(struct mosquitto* mosq, void* obj, int rc) {
  (void)mosq;
  (void)obj;
  (void)rc;
  g_connected = 0;
  fprintf(stderr, "MQTT : broker déconnecté, reconnexion en cours.\n");
}

/* Message reçu : recopier le payload, appeler la fonction de commande. */
static void mqtt_on_message(struct mosquitto* mosq, void* obj,
                            const struct mosquitto_message* msg) {
  char payload[PIRFC_MQTT_PAYLOAD_MAX];
  unsigned len = (unsigned)msg->payloadlen;

  (void)mosq;
  (void)obj;
  if (g_cmd == NULL) {
    return;
  }
  if (len >= sizeof(payload)) {
    len = sizeof(payload) - 1; /* payload trop long : tronqué */
  }
  memcpy(payload, msg->payload, len);
  payload[len] = '\0';
  g_cmd(msg->topic, payload, g_user);
}

int pirfc_mqtt_init(const char* host, int port, pirfc_mqtt_cmd_fn on_cmd,
                    void* user) {
  if (g_mosq != NULL) {
    return 0; /* déjà initialisé */
  }
  if (host == NULL) {
    host = PIRFC_MQTT_HOST;
  }
  if (port <= 0) {
    port = PIRFC_MQTT_PORT;
  }

  mosquitto_lib_init();
  g_mosq = mosquitto_new("pirfc", true, NULL);
  if (g_mosq == NULL) {
    fprintf(stderr, "MQTT : création du client impossible.\n");
    mosquitto_lib_cleanup();
    return -1;
  }
  g_cmd = on_cmd;
  g_user = user;
  mosquitto_connect_callback_set(g_mosq, mqtt_on_connect);
  mosquitto_disconnect_callback_set(g_mosq, mqtt_on_disconnect);
  mosquitto_message_callback_set(g_mosq, mqtt_on_message);

  /* Connexion asynchrone : l'aboutissement est vu au premier
     pirfc_mqtt_loop(). */
  if (mosquitto_connect(g_mosq, host, port, MQTT_KEEPALIVE_S) !=
      MOSQ_ERR_SUCCESS) {
    fprintf(stderr, "MQTT : lancement de la connexion vers %s:%d "
                    "impossible.\n",
            host, port);
    mosquitto_destroy(g_mosq);
    g_mosq = NULL;
    mosquitto_lib_cleanup();
    return -1;
  }
  return 0;
}

int pirfc_mqtt_publish(const char* topic, const char* payload, int retain) {
  if (g_mosq == NULL) {
    return -1;
  }
  if (mosquitto_publish(g_mosq, NULL, topic, (int)strlen(payload), payload, 0,
                        retain) != MOSQ_ERR_SUCCESS) {
    return -1;
  }
  return 0;
}

int pirfc_mqtt_loop(unsigned max_ms) {
  int rc;

  if (g_mosq == NULL) {
    return -1;
  }
  rc = mosquitto_loop(g_mosq, (int)max_ms, 1);
  if (rc != MOSQ_ERR_SUCCESS && rc != MOSQ_ERR_NO_CONN) {
    /* Connexion perdue (ou jamais établie) : retenter. */
    if (mosquitto_reconnect(g_mosq) != MOSQ_ERR_SUCCESS) {
      return 0; /* retenté au prochain appel */
    }
  }
  return 0;
}

int pirfc_mqtt_connected(void) {
  return g_connected;
}

void pirfc_mqtt_cleanup(void) {
  if (g_mosq == NULL) {
    return;
  }
  mosquitto_disconnect(g_mosq);
  mosquitto_destroy(g_mosq);
  g_mosq = NULL;
  g_connected = 0;
  mosquitto_lib_cleanup();
}
