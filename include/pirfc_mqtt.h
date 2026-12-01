/**
 * @file pirfc_mqtt.h
 * @brief Client MQTT du projet PirfC (échanges avec la page web).
 *
 * Le programme se connecte au broker mosquitto local, s'abonne aux
 * commandes de la page web (pirfc/cmd/#) et publie les mesures et
 * l'état du poêle (pirfc/tele/#). Le broker écoute aussi en
 * WebSocket (port 9001) : la page web dialogue directement avec lui,
 * le programme C n'a aucune partie HTTP.
 */
#ifndef PIRFC_MQTT_H
#define PIRFC_MQTT_H

/* Broker par défaut : mosquitto local. */
#define PIRFC_MQTT_HOST "localhost"
#define PIRFC_MQTT_PORT 1883

/* Préfixe des topics du projet. */
#define PIRFC_MQTT_PREFIX "pirfc/"

/* Longueur maximale d'un payload de commande accepté. */
#define PIRFC_MQTT_PAYLOAD_MAX 256

/**
 * @brief Reçoit une commande publiée par la page web.
 *
 * Appelée depuis pirfc_mqtt_loop() pour chaque message reçu sur
 * pirfc/cmd/# : le topic est complet (ex. "pirfc/cmd/mode") et le
 * payload, recopié, est terminé par '\0'.
 *
 * @param[in] topic    Topic complet du message.
 * @param[in] payload  Payload recopié (terminé par '\0').
 * @param[in] user     Pointeur utilisateur donné à pirfc_mqtt_init.
 */
typedef void (*pirfc_mqtt_cmd_fn)(const char* topic, const char* payload,
                                  void* user);

/**
 * @brief Initialise le client MQTT et lance la connexion au broker.
 *
 * La connexion est asynchrone : elle aboutit pendant les appels
 * suivants à pirfc_mqtt_loop(). Une connexion perdue est retentée
 * automatiquement dans pirfc_mqtt_loop().
 *
 * Nécessite le paquet libmosquitto-dev sur le Pi.
 *
 * @param[in] host    Adresse du broker (NULL : PIRFC_MQTT_HOST).
 * @param[in] port    Port du broker (0 : PIRFC_MQTT_PORT).
 * @param[in] on_cmd  Fonction appelée pour chaque commande reçue
 *                    (NULL : commandes ignorées).
 * @param[in] user    Pointeur passé tel quel à on_cmd.
 * @return 0 en cas de succès, -1 si la connexion ne peut pas être
 *         lancée (broker injoignable uniquement si synchrone).
 */
int pirfc_mqtt_init(const char* host, int port, pirfc_mqtt_cmd_fn on_cmd,
                    void* user);

/**
 * @brief Publie un message sur le broker.
 *
 * @param[in] topic    Topic complet (ex. "pirfc/tele/temp").
 * @param[in] payload  Payload (chaîne terminée par '\0').
 * @param[in] retain   1 = message retenu (la page le reçoit dès son
 *                     abonnement), 0 = message simple.
 * @return 0 en cas de succès, -1 si le client est mal initialisé ou
 *         si le broker est injoignable (message perdu).
 */
int pirfc_mqtt_publish(const char* topic, const char* payload, int retain);

/**
 * @brief Traite les échanges réseau pendant au plus max_ms.
 *
 * Reçoit les commandes de la page web (la fonction donnée à
 * pirfc_mqtt_init est appelée depuis ici), maintient le keepalive et
 * retente la connexion si elle est perdue.
 *
 * @param[in] max_ms  Durée maximale de l'appel, en millisecondes.
 * @return 0 en cas de succès, -1 si le client n'est pas initialisé.
 */
int pirfc_mqtt_loop(unsigned max_ms);

/**
 * @brief Indique l'état de la connexion au broker.
 *
 * @return 1 si le client est connecté, 0 sinon.
 */
int pirfc_mqtt_connected(void);

/**
 * @brief Termine le client MQTT (déconnexion propre).
 */
void pirfc_mqtt_cleanup(void);

#endif /* PIRFC_MQTT_H */
