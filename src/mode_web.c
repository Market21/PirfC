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
 * Il héberge aussi le mode REGUL : quand celui-ci est activé depuis
 * la page, chaque mesure de température alimente la régulation
 * (regul.h) qui décide de l'allumage et de l'extinction du poêle.
 *
 * La boucle s'arrête proprement sur SIGINT (Ctrl+C) ou SIGTERM
 * (arrêt du service systemd) : les connexions pigpiod et mosquitto
 * sont refermées avant de rendre la main.
 */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "config.h"
#include "chacon.h"
#include "mcz_frame.h"
#include "mode_web.h"
#include "oled.h"
#include "pirfc.h"
#include "pirfc_mqtt.h"
#include "regul.h"

/* État du poêle publié à la page web. */
typedef struct {
  int mode_auto;  /* 0 = manuel, 1 = auto */
  uint8_t power;  /* puissance : 1..5 */
  uint8_t fan;    /* ventilation : 1..5, WEB_FAN_AUTO = auto */
  int on;         /* 1 = allumé */
  char frame[MCZ_FRAME_HEXLEN]; /* dernière trame émise */
  int temp;       /* dernière température lue, -1 si inconnue */
  int hum;        /* dernière humidité lue, -1 si inconnue */
  int regul_on;   /* 1 = régulation REGUL active */
  regul_config_t regul_cfg; /* seuils et temporisations de la régulation */
  regul_etat_t regul;      /* état courant de la régulation */
  int prises[CHACON_GROUPES][CHACON_CANAUX]; /* dernier ordre envoyé */
} web_state_t;

/* Positionné par le gestionnaire d'arrêt : sortie de la boucle web. */
static volatile sig_atomic_t web_stop = 0;

/* Écran OLED détecté : l'affichage y est fait quand il vaut 1. */
static int web_oled_ok = 0;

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

/* En-tête CSV des fichiers d'historique (24 h et archives). */
#define HIST_ENTETE "epoch;temp;hum;puissance;ventilation\n"

/**
 * @brief Formate une ligne d'historique commune au fichier 24 h et à
 *        l'archive hebdomadaire.
 *
 * @param[in]  st           État courant (température/humidité incluses).
 * @param[in]  maintenant   Horodatage de la ligne.
 * @param[out] buf          Tampon de sortie (64 octets suffisent).
 * @param[in]  taille       Taille du tampon.
 */
static void web_hist_ligne(const web_state_t* st, time_t maintenant,
                           char* buf, size_t taille) {
  char t[12] = "";
  char h[12] = "";

  if (st->temp >= 0) {
    snprintf(t, sizeof(t), "%d", st->temp);
  }
  if (st->hum >= 0) {
    snprintf(h, sizeof(h), "%d", st->hum);
  }
  snprintf(buf, taille, "%ld;%s;%s;%u;%u\n", (long)maintenant, t, h,
           st->on ? (unsigned)st->power : 0,
           st->on ? (unsigned)st->fan : 0);
}

/**
 * @brief Ajoute une ligne à l'archive de la semaine en cours.
 *
 * Le fichier est nommé d'après la semaine ISO locale, par exemple
 * archive/mesures-2025-W48.csv : un changement de semaine ouvre le
 * fichier suivant, sans coupure ni doublon. Contrairement à HIST_PATH,
 * les archives ne sont jamais purgées : elles conservent tout
 * l'historique (~210 Ko par semaine).
 *
 * @param[in] ligne        Ligne déjà formatée (web_hist_ligne).
 * @param[in] maintenant   Horodatage de la ligne.
 */
static void web_hist_archive(const char* ligne, time_t maintenant) {
  char semaine[16];
  char chemin[64];
  struct tm* tm = localtime(&maintenant);
  FILE* f;

  if (tm == NULL ||
      strftime(semaine, sizeof(semaine), "%G-W%V", tm) == 0) {
    return; /* date illisible : ligne perdue pour l'archive seule */
  }
  mkdir(ARCHIVE_DIR, 0755); /* créé au premier besoin, sinon sans effet */
  snprintf(chemin, sizeof(chemin), "%s/mesures-%s.csv", ARCHIVE_DIR,
           semaine);
  f = fopen(chemin, "a");
  if (f == NULL) {
    fprintf(stderr, "Archivage impossible dans %s\n", chemin);
    return;
  }
  if (ftell(f) == 0) {
    fputs(HIST_ENTETE, f);
  }
  fputs(ligne, f);
  fclose(f);
}

/**
 * @brief Ajoute une ligne à l'historique des mesures (HIST_PATH) puis
 *        à l'archive de la semaine (web_hist_archive).
 *
 * Une ligne par appel, au format CSV :
 *   epoch;temp;hum;puissance;ventilation
 * La puissance et la ventilation valent 0 si le poêle est éteint.
 * Les champs temp/hum sont vides tant qu'aucune lecture n'a réussi.
 * HIST_PATH ne garde que les dernières 24 h (purge une fois par
 * heure) pour le graphique web ; l'archive, elle, conserve tout.
 *
 * Appelé à chaque cadence HIST_PERIOD_S et à chaque changement d'état.
 *
 * @param[in] st  État courant (température/humidité incluses).
 */
static void web_historise(const web_state_t* st) {
  static time_t derniere_purge = 0;
  char ligne[64];
  FILE* f;
  time_t now = time(NULL);

  if (now - derniere_purge >= HIST_PRUNE_S) {
    web_hist_purge(now - HIST_KEEP_S);
    derniere_purge = now;
  }

  web_hist_ligne(st, now, ligne, sizeof(ligne));

  f = fopen(HIST_PATH, "a");
  if (f == NULL) {
    fprintf(stderr, "Historisation impossible dans %s\n", HIST_PATH);
    return;
  }
  if (ftell(f) == 0) {
    fputs(HIST_ENTETE, f);
  }
  fputs(ligne, f);
  fclose(f);

  web_hist_archive(ligne, now);
}

/**
 * @brief Publie l'état du poêle sur le topic d'état (message retenu).
 *
 * Format JSON, lu par la page web :
 *   {"mode":"man","power":3,"fan":2,"on":true,"frame":"96FB...",
 *    "regul":{"actif":false,"phase":"veille","tmin":19,"tmax":21,
 *             "delaiBas":15,"delaiHaut":15,"verrou":60,"dureeMini":60}}
 *
 * Les temporisations de la régulation sont publiées en minutes.
 *
 * @param[in] st  État courant à publier.
 */
/**
 * @brief Affiche l'état du poêle sur l'écran OLED : allumage,
 *        puissance et ventilation.
 *
 * Complète les mesures DHT11 (lignes 2 et 3, rafraîchies à chaque
 * mesure) par l'état de pilotage : ligne 1 allumage, ligne 4
 * puissance, ligne 5 ventilation (valeur 1..5 ou « auto »). Sans
 * effet si l'écran est absent.
 *
 * @param[in] st  État courant du poêle.
 */
static void web_oled_etat(const web_state_t* st) {
  if (!web_oled_ok) {
    return;
  }
  pirfc_oled_printf(1, "Poele : %s", st->on ? "Allume" : "Eteint");
  pirfc_oled_printf(4, "Puissance : %u", (unsigned)st->power);
  if (st->fan == WEB_FAN_AUTO) {
    pirfc_oled_printf(5, "Ventilation : auto");
  } else {
    pirfc_oled_printf(5, "Ventilation : %u", (unsigned)st->fan);
  }
}

static void web_pub_etat(const web_state_t* st) {
  char payload[320];

  snprintf(payload, sizeof(payload),
           "{\"mode\":\"%s\",\"power\":%u,\"fan\":%u,\"on\":%s,"
           "\"frame\":\"%s\",\"regul\":{\"actif\":%s,\"phase\":\"%s\","
           "\"tmin\":%d,\"tmax\":%d,\"delaiBas\":%d,\"delaiHaut\":%d,"
           "\"verrou\":%d,\"dureeMini\":%d}}",
           st->mode_auto ? "auto" : "man", (unsigned)st->power,
           (unsigned)st->fan, st->on ? "true" : "false", st->frame,
           st->regul_on ? "true" : "false",
           regul_phase(&st->regul, &st->regul_cfg, time(NULL)),
           st->regul_cfg.temp_min, st->regul_cfg.temp_max,
           st->regul_cfg.delai_bas_s / 60,
           st->regul_cfg.delai_haut_s / 60,
           st->regul_cfg.verrou_s / 60,
           st->regul_cfg.duree_min_s / 60);
  if (pirfc_mqtt_publish(WEB_TELE_ETAT, payload, 1) != 0) {
    fprintf(stderr, "Publication de l'état impossible.\n");
  }
  web_oled_etat(st);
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

  if (st->regul_on != 0) {
    /* Commande manuelle : l'utilisateur reprend la main. */
    st->regul_on = 0;
    printf("Régulation désactivée (commande manuelle).\n");
  }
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

  if (st->regul_on != 0) {
    /* Commande manuelle : l'utilisateur reprend la main. */
    st->regul_on = 0;
    printf("Régulation désactivée (commande manuelle).\n");
  }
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
 * @brief Allume le poêle pour le compte de la régulation.
 *
 * Pilotage manuel à puissance REGUL_POWER et ventilation REGUL_FAN :
 * la trame est émise via web_envoi, l'état est publié et historisé.
 *
 * @param[in,out] st  État mis à jour (P1, vent 3, allumé).
 */
static void web_regul_allumer(web_state_t* st) {
  char frame[MCZ_FRAME_HEXLEN];

  printf("Régulation : allumage (P%d, vent %d).\n", REGUL_POWER, REGUL_FAN);
  st->mode_auto = 0;
  st->power = REGUL_POWER;
  st->fan = REGUL_FAN;
  st->on = 1;
  if (mcz_frame_power(st->fan, st->power, true, frame) == 0) {
    web_envoi(st, frame);
  } else {
    fprintf(stderr, "Régulation : trame d'allumage invalide.\n");
  }
  web_historise(st);
}

/**
 * @brief Éteint le poêle pour le compte de la régulation.
 *
 * La trame d'extinction reprend la puissance et la ventilation
 * courantes (celles posées à l'allumage, sauf réglage entre-temps).
 *
 * @param[in,out] st  État mis à jour (éteint).
 */
static void web_regul_eteindre(web_state_t* st) {
  char frame[MCZ_FRAME_HEXLEN];

  printf("Régulation : extinction.\n");
  st->on = 0;
  if (mcz_frame_power(st->fan, st->power, false, frame) == 0) {
    web_envoi(st, frame);
  } else {
    fprintf(stderr, "Régulation : trame d'extinction invalide.\n");
  }
  web_historise(st);
}

/**
 * @brief Commande d'activation de la régulation : "on" ou "off".
 *
 * À l'activation, l'état de la régulation repart à zéro ; si le poêle
 * est déjà allumé, la régulation le considère en fonctionnement et
 * gérera son extinction. À la désactivation, le poêle est laissé
 * dans son état courant.
 *
 * @param[in,out] st      État mis à jour.
 * @param[in]     payload "on" ou "off".
 */
static void web_cmd_regul(web_state_t* st, const char* payload) {
  int on = strcmp(payload, "on") == 0;

  if (!on && strcmp(payload, "off") != 0) {
    fprintf(stderr, "Commande web régulation invalide : %s\n", payload);
    return;
  }
  st->regul_on = on ? 1 : 0;
  if (on) {
    regul_init(&st->regul);
    if (st->on) {
      st->regul.poele_on = 1;
      st->regul.allume_le = time(NULL);
    }
    printf("Commande web : régulation activée (seuils %d-%d °C).\n",
           st->regul_cfg.temp_min, st->regul_cfg.temp_max);
  } else {
    printf("Commande web : régulation désactivée.\n");
  }
  web_pub_etat(st);
  web_historise(st);
}

/**
 * @brief Applique un réglage de la régulation (seuils ou délais).
 *
 * Topics acceptés (payload = valeur, en minutes pour les délais) :
 *   - WEB_CMD_REGUL_TMIN / TMAX : seuils en °C (5..30 / 10..35) ;
 *   - WEB_CMD_REGUL_DELAI_BAS / HAUT : 1..1440 minutes ;
 *   - WEB_CMD_REGUL_DELAI_VERROU / MINI : 0..1440 minutes.
 *
 * La modification est d'abord appliquée à une copie : elle n'est
 * conservée que si les réglages restent cohérents (seuil bas strictement
 * inférieur au seuil haut).
 *
 * @param[in,out] st      État mis à jour.
 * @param[in]     topic   Topic complet reçu.
 * @param[in]     payload Valeur reçue de la page.
 */
static void web_cmd_regul_reglage(web_state_t* st, const char* topic,
                                  const char* payload) {
  regul_config_t cfg = st->regul_cfg;
  long v = strtol(payload, NULL, 10);
  const char* nom = NULL;
  const char* erreur = NULL;

  if (strcmp(topic, WEB_CMD_REGUL_TMIN) == 0) {
    if (v < 5 || v > 30) {
      erreur = "seuil bas hors plage (5 à 30 °C)";
    } else {
      cfg.temp_min = (int)v;
      nom = "seuil bas";
    }
  } else if (strcmp(topic, WEB_CMD_REGUL_TMAX) == 0) {
    if (v < 10 || v > 35) {
      erreur = "seuil haut hors plage (10 à 35 °C)";
    } else {
      cfg.temp_max = (int)v;
      nom = "seuil haut";
    }
  } else if (strcmp(topic, WEB_CMD_REGUL_DELAI_BAS) == 0) {
    if (v < 1 || v > 1440) {
      erreur = "délai hors plage (1 à 1440 minutes)";
    } else {
      cfg.delai_bas_s = (int)v * 60;
      nom = "délai seuil bas";
    }
  } else if (strcmp(topic, WEB_CMD_REGUL_DELAI_HAUT) == 0) {
    if (v < 1 || v > 1440) {
      erreur = "délai hors plage (1 à 1440 minutes)";
    } else {
      cfg.delai_haut_s = (int)v * 60;
      nom = "délai seuil haut";
    }
  } else if (strcmp(topic, WEB_CMD_REGUL_DELAI_VERROU) == 0) {
    if (v < 0 || v > 1440) {
      erreur = "verrouillage hors plage (0 à 1440 minutes)";
    } else {
      cfg.verrou_s = (int)v * 60;
      nom = "verrouillage";
    }
  } else if (strcmp(topic, WEB_CMD_REGUL_DELAI_MINI) == 0) {
    if (v < 0 || v > 1440) {
      erreur = "durée mini hors plage (0 à 1440 minutes)";
    } else {
      cfg.duree_min_s = (int)v * 60;
      nom = "durée mini";
    }
  }

  if (nom == NULL || !regul_config_valide(&cfg)) {
    fprintf(stderr, "Réglage régulation %s refusé : %s\n",
            nom ? nom : topic, erreur ? erreur : "réglages incohérents");
    return;
  }
  st->regul_cfg = cfg;
  printf("Commande web : %s de la régulation réglé à %s.\n", nom, payload);
  web_pub_etat(st);
  web_historise(st);
}

/**
 * @brief Évalue la régulation sur une mesure de température.
 *
 * Appelé à chaque lecture DHT11 réussie quand la régulation est
 * active ; exécute l'action demandée par regul_evaluer.
 *
 * @param[in,out] st    État du poêle (régulation incluse).
 * @param[in]     temp  Température mesurée en degrés Celsius.
 */
static void web_regul_mesure(web_state_t* st, int temp) {
  regul_action_t action;

  action = regul_evaluer(&st->regul, &st->regul_cfg, time(NULL), temp);
  if (action == REGUL_ALLUMER) {
    web_regul_allumer(st);
  } else if (action == REGUL_ETEINDRE) {
    web_regul_eteindre(st);
  }
}

/**
 * @brief Publie l'état des 16 prises Chacon (message retenu).
 *
 * Payload JSON lu par la page web, une clé par adresse :
 *   {"A1":0,"A2":1,...,"D4":0}
 * Les prises ne renvoient rien : la valeur publiée est le dernier
 * ordre envoyé, remis à zéro (éteint) au démarrage du programme.
 *
 * @param[in] st  État courant (prises incluses).
 */
static void web_pub_prises(const web_state_t* st) {
  char payload[192];
  int g;
  int c;
  int n = 0;

  n = snprintf(payload, sizeof(payload), "{");
  for (g = 1; g <= CHACON_GROUPES; g++) {
    for (c = 1; c <= CHACON_CANAUX; c++) {
      if (n > (int)sizeof(payload) - 16) {
        break; /* ne peut pas arriver : 16 x 10 caractères maxi */
      }
      n += snprintf(payload + n, sizeof(payload) - (size_t)n,
                    "%s\"%c%d\":%d", (g == 1 && c == 1) ? "" : ",",
                    'A' + g - 1, c, st->prises[g - 1][c - 1] ? 1 : 0);
    }
  }
  snprintf(payload + n, sizeof(payload) - (size_t)n, "}");
  if (pirfc_mqtt_publish(WEB_TELE_PRISES, payload, 1) != 0) {
    fprintf(stderr, "Publication de l'état des prises impossible.\n");
  }
}

/**
 * @brief Commande d'une prise Chacon : payload « groupe canal on|off ».
 *
 * Le groupe (1 à 4 = A à D) et le canal (1 à 4) désignent la prise
 * par ses sélecteurs ; l'état est « on » ou « off ». La commande
 * radio est émise sur le même émetteur que le poêle (TX_GPIO), l'état
 * est mémorisé puis publié à la page.
 *
 * @param[in,out] st      État mis à jour (prises).
 * @param[in]     payload « groupe canal on|off », ex. « 1 1 on ».
 */
static void web_cmd_prise(web_state_t* st, const char* payload) {
  char etat[8];
  int g;
  int c;
  int on;

  if (sscanf(payload, "%d %d %7s", &g, &c, etat) != 3 ||
      g < 1 || g > CHACON_GROUPES || c < 1 || c > CHACON_CANAUX) {
    fprintf(stderr, "Commande web prise invalide : %s\n", payload);
    return;
  }
  if (strcmp(etat, "on") == 0) {
    on = 1;
  } else if (strcmp(etat, "off") == 0) {
    on = 0;
  } else {
    fprintf(stderr, "Commande web prise invalide : %s\n", payload);
    return;
  }

  if (pirfc_chacon_send(TX_GPIO, g, c, on) != 0) {
    fprintf(stderr, "Prise %c%d : émission impossible (pigpiod ?).\n",
            'A' + g - 1, c);
    return;
  }
  st->prises[g - 1][c - 1] = on;
  printf("Prise %c%d : %s.\n", 'A' + g - 1, c, on ? "allumée" : "éteinte");
  fflush(stdout);
  web_pub_prises(st);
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
  } else if (strcmp(topic, WEB_CMD_REGUL) == 0) {
    web_cmd_regul(st, payload);
  } else if (strcmp(topic, WEB_CMD_REGUL_TMIN) == 0 ||
             strcmp(topic, WEB_CMD_REGUL_TMAX) == 0 ||
             strcmp(topic, WEB_CMD_REGUL_DELAI_BAS) == 0 ||
             strcmp(topic, WEB_CMD_REGUL_DELAI_HAUT) == 0 ||
             strcmp(topic, WEB_CMD_REGUL_DELAI_VERROU) == 0 ||
             strcmp(topic, WEB_CMD_REGUL_DELAI_MINI) == 0) {
    web_cmd_regul_reglage(st, topic, payload);
  } else if (strcmp(topic, WEB_CMD_PRISE) == 0) {
    web_cmd_prise(st, payload);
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
  /* manuel, P1, vent 1, off ; régulation inactive, réglages par défaut
     de config.h (état de régulation remis à zéro). */
  web_state_t st = {0,       1,          1,        0, "",
                    -1,      -1,         0,
                    {REGUL_TEMP_MIN, REGUL_TEMP_MAX,
                     REGUL_SEUIL_BAS_MIN * 60, REGUL_SEUIL_HAUT_MIN * 60,
                     REGUL_VERROU_MIN * 60, REGUL_DUREE_MINI_MIN * 60},
                    {0, 0, 0, 0, 0},
                    {{0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}}};
  time_t next_measure = time(NULL);
  time_t next_hist = time(NULL); /* première ligne dès le départ */
  struct sigaction arret;
  int was_connected = 0;
  time_t next_oled_try = time(NULL); /* retry si écran absent au départ */

  printf("Pilotage web : broker MQTT %s:%d, mesures DHT11 toutes les "
         "%d s.\n",
         PIRFC_MQTT_HOST, PIRFC_MQTT_PORT, WEB_SENSOR_PERIOD_S);
  printf("Page web : http://poele.home (ou http://<ip-du-pi>)\n");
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

  /* Écran OLED : même exemple que le mode 2, les mesures y sont
     affichées en service. S'il est absent, le pilotage continue :
     au démarrage du Pi, le service peut partir avant que le bus I2C
     soit prêt, on le retente donc périodiquement dans la boucle. */
  web_oled_ok = (pirfc_oled_init() == 0);
  if (web_oled_ok) {
    pirfc_oled_printf(0, "PirfC - Poele");
    web_oled_etat(&st);
  } else {
    printf("Écran OLED indisponible (adresse 0x%02X sur i2c-%d) : "
           "nouvel essai dans la boucle de service.\n",
           OLED_I2C_ADDR, OLED_I2C_BUS);
  }
  fflush(stdout);

  /* Arrêt propre : Ctrl+C (console) ou systemctl stop (service). */
  memset(&arret, 0, sizeof(arret));
  arret.sa_handler = web_arret;
  sigaction(SIGINT, &arret, NULL);
  sigaction(SIGTERM, &arret, NULL);

  while (!web_stop) {
    pirfc_mqtt_loop(200);

    /* Écran OLED : retenter tant qu'il est absent (cas du démarrage
       du service avant l'enregistrement du bus I2C par le noyau). */
    if (!web_oled_ok && time(NULL) >= next_oled_try) {
      next_oled_try = time(NULL) + 10;
      if (pirfc_oled_init() == 0) {
        web_oled_ok = 1;
        pirfc_oled_printf(0, "PirfC - Poele");
        web_oled_etat(&st);
        printf("Écran OLED détecté : affichage activé.\n");
        fflush(stdout);
      }
    }

    /* Connexion (re)établie : republier l'état pour la page. */
    if (!was_connected && pirfc_mqtt_connected()) {
      web_pub_etat(&st);
      web_pub_prises(&st);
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
        if (web_oled_ok) {
          pirfc_oled_printf(2, "Temp : %d °C", temp);
          pirfc_oled_printf(3, "Hum  : %d %%", hum);
        }
        if (st.regul_on != 0) {
          web_regul_mesure(&st, temp);
        }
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
  pirfc_oled_cleanup();
  pirfc_dht11_cleanup();
  pirfc_signal_cleanup();
  printf("Pilotage web terminé.\n");
  return 0;
}
