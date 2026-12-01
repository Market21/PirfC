/**
 * @file main.c
 * @brief Point d'entrée du projet PirfC
 */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "mcz_frame.h"
#include "pirfc.h"
#include "pirfc_mqtt.h"

/* GPIO du test radio : émission sur GPIO 17, réception sur GPIO 27. */
#define TX_GPIO 17 /* broche physique 11 */
#define RX_GPIO 27 /* broche physique 13 */

/* Délais du test radio. */
#define TX_PERIOD_S 3          /* pause entre deux émissions */
#define RX_TIMEOUT_MS 2000     /* durée d'une écoute du récepteur */
#define MCZ_RX_TIMEOUT_MS 5000 /* écoute d'une trame MCZ après émission */
#define MCZ_POLL_MS 1000       /* scrutation : pause avant re-test de l'arrêt */

/* Durées des modes proposés par le menu. */
#define MODE_RADIO_S 20       /* test émission/réception */
#define MODE_DHT11_S 20       /* lecture du capteur DHT11 */
#define MODE_DHT11_PERIOD_S 1 /* pause entre deux mesures DHT11 */
#define MODE_RX_S 60          /* mode réception seule */

/* Journal des trames reçues (relatif au répertoire d'exécution). */
#define LOG_PATH "trames.log"

/* Longueur d'une trame utile : 7 messages de 12 bits = 21 chiffres. */
#define FRAME_DIGITS 21
#define FRAME_BUF_SIZE (FRAME_DIGITS + 1)

/* Topics MQTT du pilotage web (préfixe défini dans pirfc_mqtt.h). */
#define WEB_CMD_MODE  PIRFC_MQTT_PREFIX "cmd/mode"
#define WEB_CMD_POWER PIRFC_MQTT_PREFIX "cmd/power"
#define WEB_CMD_FAN   PIRFC_MQTT_PREFIX "cmd/fan"
#define WEB_CMD_ONOFF PIRFC_MQTT_PREFIX "cmd/onoff"
#define WEB_CMD_FRAME PIRFC_MQTT_PREFIX "cmd/frame"
#define WEB_TELE_TEMP PIRFC_MQTT_PREFIX "tele/temp"
#define WEB_TELE_HUM  PIRFC_MQTT_PREFIX "tele/hum"
#define WEB_TELE_ETAT PIRFC_MQTT_PREFIX "tele/etat"

/* Cadence des mesures DHT11 publiées à la page web. */
#define WEB_SENSOR_PERIOD_S 5

/* Ventilation MCZ « auto ». */
#define WEB_FAN_AUTO 6

/* Historique des mesures pour le graphique de la page web (CSV,
   créé dans le répertoire d'exécution). */
#define HIST_PATH "mesures.csv"
#define HIST_TMP "mesures.csv.tmp"
#define HIST_PERIOD_S 60          /* une ligne périodique par minute */
#define HIST_KEEP_S (24 * 60 * 60) /* conservation : dernières 24 h */
#define HIST_PRUNE_S (60 * 60)     /* purge des vieilles lignes : 1/h */

/**
 * @brief Récupère la dernière trame attendue présente dans le tube (une par
 *        émission, publiée par le processus émetteur avant d'émettre).
 *
 * @param[in]  fd   Descripteur du tube (lecture, mode non bloquant).
 * @param[out] out  Tampon de sortie (FRAME_BUF_SIZE octets).
 * @return 0 si une trame est disponible, -1 sinon.
 */
static int expected_from_pipe(int fd, char* out) {
  char buf[512];
  char* last = NULL;
  char* line;
  ssize_t n = read(fd, buf, sizeof(buf) - 1);

  if (n <= 0) {
    return -1; /* rien en attente */
  }
  buf[n] = '\0';

  line = strtok(buf, "\n");
  while (line != NULL) {
    if (strlen(line) == FRAME_DIGITS) {
      last = line; /* garder la dernière trame valide */
    }
    line = strtok(NULL, "\n");
  }
  if (last == NULL) {
    return -1;
  }
  strcpy(out, last);
  return 0;
}

/**
 * @brief Délai restant avant une échéance, plafonné à max_s.
 *
 * @param[in] end    Échéance (valeur de time()).
 * @param[in] max_s   Plafond du délai, en secondes.
 * @return Le délai en secondes (0 si l'échéance est atteinte).
 */
static unsigned remaining_s(time_t end, unsigned max_s) {
  time_t left = end - time(NULL);

  if (left <= 0) {
    return 0;
  }
  return (unsigned)left > max_s ? max_s : (unsigned)left;
}

/**
 * @brief Mode 1 : test radio émission/réception de trames aléatoires.
 *
 * Comme l'émission (~0,41 s) et l'écoute doivent se chevaucher, le fork a
 * lieu avant toute connexion pigpiod : chaque processus ouvre la sienne.
 * Le processus émetteur publie la trame attendue dans un tube avant
 * d'émettre ; le récepteur la compare à la trame décodée, puis la
 * journalise. Les deux boucles s'arrêtent après MODE_RADIO_S secondes.
 *
 * @return 0 en cas de succès, -1 en cas d'erreur système (tube, fork).
 */
static int mode_radio(void) {
  char frame[FRAME_BUF_SIZE];
  pid_t pid;
  int pipe_fd[2];
  time_t end = time(NULL) + MODE_RADIO_S;

  printf("Test radio : émission GPIO %d, réception GPIO %d, durée %d s.\n",
         TX_GPIO, RX_GPIO, MODE_RADIO_S);
  printf(
      "Trames aléatoires, comparées via un tube. Boucle directe : "
      "relier GPIO %d à GPIO %d, masse commune.\n",
      TX_GPIO, RX_GPIO);
  fflush(stdout);

  if (pipe(pipe_fd) != 0) {
    perror("pipe");
    return -1;
  }

  pid = fork();
  if (pid < 0) {
    perror("fork");
    close(pipe_fd[0]);
    close(pipe_fd[1]);
    return -1;
  }

  if (pid == 0) {
    /* --- Processus récepteur : écoute jusqu'à l'échéance ---------- */
    char received[FRAME_BUF_SIZE];
    char expected[FRAME_BUF_SIZE] = "";
    unsigned listen_nr = 0;

    close(pipe_fd[1]); /* écriture inutile côté récepteur */
    fcntl(pipe_fd[0], F_SETFL, O_NONBLOCK);

    while (time(NULL) < end) {
      if (pirfc_signal_receive(RX_GPIO, received, sizeof(received),
                               RX_TIMEOUT_MS) == 0) {
        int cmp = -1; /* -1 inconnue, 0 identique, 1 différente */

        if (expected_from_pipe(pipe_fd[0], expected) == 0) {
          cmp = (strcmp(received, expected) == 0) ? 0 : 1;
        }
        if (cmp == 0) {
          printf("Réception %u : %s (identique à l'émission)\n", listen_nr,
                 received);
        } else if (cmp == 1) {
          printf("Réception %u : %s (attendue : %s)\n", listen_nr, received,
                 expected);
        } else {
          printf("Réception %u : %s (attendue inconnue)\n", listen_nr,
                 received);
        }
        /* Journalisation : trame brute + données utiles, horodatées. */
        if (pirfc_outils_log_frame(LOG_PATH, received) != 0) {
          fprintf(stderr, "Journalisation impossible dans %s\n", LOG_PATH);
        }
      } else {
        printf("Écoute %u : rien en %u ms.\n", listen_nr, RX_TIMEOUT_MS);
      }
      fflush(stdout);
      listen_nr++;
    }
    pirfc_signal_cleanup();
    close(pipe_fd[0]);
    _exit(0); /* ne pas revider les tampons hérités du parent */
  }

  /* --- Processus émetteur : trame aléatoire toutes les TX_PERIOD_S - */
  close(pipe_fd[0]); /* lecture inutile côté émetteur */

  while (time(NULL) < end) {
    if (pirfc_outils_random_frame(frame, sizeof(frame)) != 0) {
      fprintf(stderr, "Génération aléatoire impossible.\n");
      break;
    }
    /* Publier la trame attendue AVANT d'émettre : le récepteur vide le
       tube une fois la trame décodée et garde la dernière publiée. */
    if (write(pipe_fd[1], frame, FRAME_DIGITS) != FRAME_DIGITS ||
        write(pipe_fd[1], "\n", 1) != 1) {
      fprintf(stderr, "Tube indisponible.\n");
      break;
    }
    if (pirfc_signal_send(TX_GPIO, frame) != 0) {
      fprintf(stderr, "Émission impossible (pigpiod ? format ?)\n");
      break;
    }
    printf("Trame émise : %s\n", frame);
    fflush(stdout);
    sleep(remaining_s(end, TX_PERIOD_S));
  }
  close(pipe_fd[1]);
  waitpid(pid, NULL, 0);
  pirfc_signal_cleanup();
  printf("Test radio terminé (%d s).\n", MODE_RADIO_S);
  return 0;
}

/**
 * @brief Mode 2 : lecture du DHT11 (température / humidité) sur GPIO 4,
 *        une mesure toutes les MODE_DHT11_PERIOD_S secondes pendant
 *        MODE_DHT11_S secondes.
 *
 * @return 0 en cas de succès, -1 si pigpiod est injoignable.
 */
static int mode_dht11(void) {
  time_t end = time(NULL) + MODE_DHT11_S;

  if (pirfc_dht11_init() != 0) {
    fprintf(stderr,
            "Erreur : impossible de contacter pigpiod.\n"
            "Vérifiez qu'il est actif : sudo systemctl status pigpiod\n");
    return -1;
  }
  printf("DHT11 initialisé sur GPIO 4 : lecture pendant %d s.\n", MODE_DHT11_S);
  fflush(stdout);

  while (time(NULL) < end) {
    int temp = 0;
    int hum = 0;

    if (pirfc_dht11_read(&temp, &hum) == 0) {
      printf("Température : %d °C   Humidité : %d %%\n", temp, hum);
    } else {
      printf("Lecture DHT11 échouée, nouvel essai dans %d s.\n",
             MODE_DHT11_PERIOD_S);
    }
    fflush(stdout);
    sleep(remaining_s(end, MODE_DHT11_PERIOD_S));
  }
  pirfc_dht11_cleanup();
  printf("Lecture DHT11 terminée (%d s).\n", MODE_DHT11_S);
  return 0;
}

/**
 * @brief Mode 3 : réception seule sur GPIO RX_GPIO pendant MODE_RX_S
 *        secondes.
 *
 * Les données utiles reçues sont affichées ; chaque trame (brute et
 * utiles) est journalisée dans LOG_PATH par pirfc_outils_log_frame.
 *
 * @return 0 en cas de succès, -1 en cas d'erreur.
 */
static int mode_reception(void) {
  char received[FRAME_BUF_SIZE];
  unsigned listen_nr = 0;
  time_t end = time(NULL) + MODE_RX_S;

  printf("Mode réception : écoute GPIO %d pendant %d s.\n", RX_GPIO, MODE_RX_S);
  printf("Données utiles affichées, trames journalisées dans %s.\n", LOG_PATH);
  fflush(stdout);

  while (time(NULL) < end) {
    if (pirfc_signal_receive(RX_GPIO, received, sizeof(received),
                             RX_TIMEOUT_MS) == 0) {
      printf("Réception %u : données utiles %s\n", listen_nr, received);
      if (pirfc_outils_log_frame(LOG_PATH, received) != 0) {
        fprintf(stderr, "Journalisation impossible dans %s\n", LOG_PATH);
      }
    } else {
      printf("Écoute %u : rien en %u ms.\n", listen_nr, RX_TIMEOUT_MS);
    }
    fflush(stdout);
    listen_nr++;
  }
  pirfc_signal_cleanup();
  printf("Mode réception terminé (%d s).\n", MODE_RX_S);
  return 0;
}

/**
 * @brief Mode 4 : purge du journal des trames (LOG_PATH).
 *
 * @return 0 en cas de succès, -1 si le fichier n'existe pas ou
 *         ne peut pas être supprimé.
 */
static int mode_purge(void) {
  if (remove(LOG_PATH) != 0) {
    if (errno == ENOENT) {
      printf("Aucun journal à purger (%s inexistant).\n", LOG_PATH);
    } else {
      fprintf(stderr, "Impossible de supprimer %s : %s\n", LOG_PATH,
              strerror(errno));
    }
    return -1;
  }
  printf("Journal %s purgé.\n", LOG_PATH);
  return 0;
}

/* Vide le reste de la ligne courante sur l'entrée standard. */
static void flush_line(void) {
  int c;
  do {
    c = getchar();
  } while (c != '\n' && c != EOF);
}

/**
 * @brief Lit un entier au clavier entre min et max.
 *
 * Redemande tant que la valeur est invalide.
 *
 * @param[in] prompt  Texte affiché avant la saisie.
 * @param[in] min     Borne inférieure acceptée.
 * @param[in] max     Borne supérieure acceptée.
 * @return La valeur saisie, -1 en cas de fin d'entrée (annulation).
 */
static int read_int_in_range(const char* prompt, int min, int max) {
  int v;

  for (;;) {
    printf("%s (%d-%d) : ", prompt, min, max);
    fflush(stdout);
    if (scanf("%d", &v) == 1) {
      flush_line();
      if (v >= min && v <= max) {
        return v;
      }
    } else {
      if (feof(stdin)) {
        flush_line();
        return -1; /* annulation */
      }
      flush_line();
    }
    printf("Valeur invalide, recommencez.\n");
  }
}

/**
 * @brief Demande une confirmation o/n à l'utilisateur.
 *
 * @param[in] prompt  Texte de la question.
 * @return true si la réponse est « o », false sinon.
 */
static bool read_confirm(const char* prompt) {
  int c;

  printf("%s (o/n) : ", prompt);
  fflush(stdout);
  c = getchar();
  if (c == EOF) {
    return false;
  }
  flush_line();
  return (c == 'o' || c == 'O');
}

/**
 * @brief Émet une trame puis écoute pour journaliser la trame reçue.
 *
 * L'émission bloque ~0,41 s (5 répétitions) ; l'écoute qui suit permet
 * de vérifier et journaliser la trame décodée (boucle directe GPIO
 * TX_GPIO -> RX_GPIO).
 *
 * @param[in] frame  Trame utile (21 chiffres hexa).
 * @return 0 en cas de succès, -1 en cas d'échec de l'émission.
 */
static int send_frame_and_log(const char* frame) {
  char received[FRAME_BUF_SIZE];

  if (pirfc_signal_send(TX_GPIO, frame) != 0) {
    fprintf(stderr, "Émission impossible (pigpiod ? format ?)\n");
    return -1;
  }
  printf("Trame émise : %s\n", frame);
  fflush(stdout);

  if (pirfc_signal_receive(RX_GPIO, received, sizeof(received),
                           MCZ_RX_TIMEOUT_MS) == 0) {
    printf("Trame reçue : %s (%s)\n", received,
           strcmp(received, frame) == 0 ? "identique" : "différente");
    if (pirfc_outils_log_frame(LOG_PATH, received) != 0) {
      fprintf(stderr, "Journalisation impossible dans %s\n", LOG_PATH);
    }
  } else {
    printf("Aucune trame reçue en %u ms.\n", MCZ_RX_TIMEOUT_MS);
  }
  fflush(stdout);
  return 0;
}

/**
 * @brief Lit le choix d'un sous-menu (une ligne, un entier).
 *
 * @return L'entier saisi, -1 si la ligne est invalide, 0 en cas de
 *         fin d'entrée.
 */
static int read_choice(void) {
  int choice;

  if (scanf("%d", &choice) != 1) {
    if (feof(stdin)) {
      flush_line();
      return 0;
    }
    choice = -1;
  }
  flush_line();
  return choice;
}

/**
 * @brief Sous-menu du mode 5 : test d'émission de trames MCZ.
 *
 * Dès l'entrée, un processus fils scrute la réception sur RX_GPIO :
 * chaque trame reçue est affichée et journalisée dans LOG_PATH. La
 * scrutation s'arrête à la sortie du sous-menu (octet d'arrêt envoyé
 * dans un tube, testé entre deux écoutes de MCZ_POLL_MS).
 *
 * Option 1 : passage en mode MAN (allumage, trame identique à ON P1)
 * ou AUTO. Option 2 : commande ON/OFF avec choix de la puissance (1-5)
 * et de la ventilation (1-5), confirmation puis émission. La trame est
 * affichée avant chaque envoi ; l'émission est suivie d'une écoute pour
 * journaliser la trame reçue.
 */
static void menu_mcz(void) {
  char frame[MCZ_FRAME_HEXLEN];
  uint8_t vent = 1; /* ventilation courante, mise à jour par l'option 2 */
  int stop_fd[2];
  pid_t pid = -1;

  /* Lancer la scrutation de la réception avant d'afficher le menu :
     le fork précède toute connexion pigpiod, chaque processus ouvre
     la sienne (comme pour le mode radio). */
  if (pipe(stop_fd) != 0) {
    perror("pipe");
  } else {
    pid = fork();
    if (pid < 0) {
      perror("fork");
      close(stop_fd[0]);
      close(stop_fd[1]);
    } else if (pid == 0) {
      /* --- Processus scrutateur : réception jusqu'à l'arrêt -------- */
      char received[FRAME_BUF_SIZE];
      unsigned listen_nr = 0;

      close(stop_fd[1]); /* écriture inutile côté scrutateur */
      fcntl(stop_fd[0], F_SETFL, O_NONBLOCK);

      for (;;) {
        char dummy;

        if (read(stop_fd[0], &dummy, 1) == 1) {
          break; /* arrêt demandé par le menu */
        }
        if (pirfc_signal_receive(RX_GPIO, received, sizeof(received),
                                 MCZ_POLL_MS) == 0) {
          printf("Scrutation %u : trame reçue %s\n", listen_nr, received);
          if (pirfc_outils_log_frame(LOG_PATH, received) != 0) {
            fprintf(stderr, "Journalisation impossible dans %s\n", LOG_PATH);
          }
          fflush(stdout);
          listen_nr++;
        }
      }
      pirfc_signal_cleanup();
      close(stop_fd[0]);
      _exit(0); /* ne pas revider les tampons hérités du parent */
    } else {
      close(stop_fd[0]); /* lecture inutile côté menu */
    }
  }

  printf("Scrutation de la réception GPIO %d active pendant le menu.\n",
         RX_GPIO);

  for (;;) {
    int choice;

    printf("\n--- Test émission trame MCZ ---\n");
    printf("1 - Pilotage : mode MAN ou AUTO\n");
    printf("2 - Commande : puissance, ventilation, ON/OFF\n");
    printf("0 - Retour au menu principal\n");
    printf("Choix : ");
    fflush(stdout);

    choice = read_choice();

    if (choice == 0) {
      break;
    }

    if (choice == 1) {
      /* Pilotage : MAN = allumage (trame identique à ON P1), AUTO =
         mode automatique (capturé avec ventilation en auto). */
      int mode = read_int_in_range("Pilotage (1 = MAN, 2 = AUTO)", 1, 2);

      if (mode == 1 && mcz_frame_power(vent, 1, true, frame) == 0) {
        printf("Mode MAN : allumage, trame ON P1, ventilation %u.\n", vent);
        printf("Trame : %s\n", frame);
        send_frame_and_log(frame);
      } else if (mode == 2 && mcz_frame_mode_auto(0, frame) == 0) {
        printf("Mode AUTO.\n");
        printf("Trame : %s\n", frame);
        send_frame_and_log(frame);
      } else if (mode < 0) {
        printf("Commande annulée.\n");
      } else {
        fprintf(stderr, "Trame impossible à construire.\n");
      }
    } else if (choice == 2) {
      /* Commande : puissance, ventilation puis ON ou OFF. */
      int p = read_int_in_range("Puissance", 1, 5);
      int v;
      int on;

      if (p < 0) {
        printf("Commande annulée.\n");
        continue;
      }
      v = read_int_in_range("Ventilation", 1, 5);
      if (v < 0) {
        printf("Commande annulée.\n");
        continue;
      }
      on = read_int_in_range("Commande (1 = ON, 2 = OFF)", 1, 2);
      if (on < 0) {
        printf("Commande annulée.\n");
        continue;
      }

      if (mcz_frame_power((uint8_t)v, (uint8_t)p, on == 1, frame) != 0) {
        fprintf(stderr, "Trame impossible à construire.\n");
        continue;
      }
      vent = (uint8_t)v;

      printf("Commande %s : puissance %d, ventilation %d.\n",
             on == 1 ? "ON" : "OFF", p, v);
      printf("Trame : %s\n", frame);
      if (read_confirm("Confirmer l'envoi")) {
        send_frame_and_log(frame);
      } else {
        printf("Envoi annulé.\n");
      }
    } else {
      printf("Choix invalide, recommencez.\n");
    }
  }

  /* Arrêter la scrutation : l'octet d'arrêt est vu par le fils entre
     deux écoutes (au pire MCZ_POLL_MS plus tard), puis on le récolte. */
  if (pid > 0) {
    if (write(stop_fd[1], "s", 1) != 1) {
      fprintf(stderr, "Tube indisponible : scrutation non arrêtée.\n");
    }
    close(stop_fd[1]);
    waitpid(pid, NULL, 0);
  }
  pirfc_signal_cleanup();
  printf("Scrutation de réception arrêtée.\n");
}

/* ---------------------------------------------------------------- */
/* Mode 6 : pilotage web (MQTT)                                     */
/* ---------------------------------------------------------------- */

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

/* Positionné par le gestionnaire SIGINT : sortie de la boucle web. */
static volatile sig_atomic_t web_stop = 0;

/**
 * @brief Gestionnaire SIGINT du mode web : demande l'arrêt de la boucle.
 *
 * @param[in] sig  Numéro du signal reçu (SIGINT).
 */
static void web_sigint(int sig) {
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
 * @brief Traite une commande reçue de la page web (callback MQTT).
 *
 * Commandes acceptées (payload terminé par '\0') :
 *   - cmd/mode  : "auto" (trame mode auto) ou "man" (trame ON avec la
 *     puissance et la ventilation définies) ;
 *   - cmd/power : "1".."5" (mise à jour, pas d'émission) ;
 *   - cmd/fan   : "1".."5" ou "auto" (mise à jour, pas d'émission) ;
 *   - cmd/onoff : "on" ou "off" (trame puissance avec les valeurs
 *     définies) ;
 *   - cmd/frame : trame brute (21 chiffres hexa) émise telle quelle.
 *
 * Les commandes invalides sont ignorées avec un message d'erreur.
 *
 * @param[in] topic    Topic complet du message.
 * @param[in] payload  Payload du message.
 * @param[in] user      État du poêle (web_state_t*).
 */
static void web_cmd(const char* topic, const char* payload, void* user) {
  web_state_t* st = user;
  char frame[MCZ_FRAME_HEXLEN];
  long v = strtol(payload, NULL, 10);

  if (strcmp(topic, WEB_CMD_MODE) == 0) {
    if (strcmp(payload, "auto") == 0 &&
        mcz_frame_mode_auto(0, frame) == 0) {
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
  } else if (strcmp(topic, WEB_CMD_POWER) == 0) {
    if (v >= 1 && v <= 5) {
      st->power = (uint8_t)v;
      printf("Commande web : puissance %ld.\n", v);
      web_pub_etat(st);
      web_historise(st);
    } else {
      fprintf(stderr, "Commande web puissance invalide : %s\n", payload);
    }
  } else if (strcmp(topic, WEB_CMD_FAN) == 0) {
    if (strcmp(payload, "auto") == 0) {
      st->fan = WEB_FAN_AUTO;
      printf("Commande web : ventilation auto.\n");
      web_pub_etat(st);
      web_historise(st);
    } else if (v >= 1 && v <= 5) {
      st->fan = (uint8_t)v;
      printf("Commande web : ventilation %ld.\n", v);
      web_pub_etat(st);
      web_historise(st);
    } else {
      fprintf(stderr, "Commande web ventilation invalide : %s\n", payload);
    }
  } else if (strcmp(topic, WEB_CMD_ONOFF) == 0) {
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
 * @brief Mode 6 : pilotage du poêle depuis la page web via MQTT.
 *
 * Le programme se connecte au broker mosquitto local (paquets
 * mosquitto + libmosquitto-dev), s'abonne aux commandes de la page
 * (pirfc/cmd/#) et publie :
 *   - la température et l'humidité du DHT11 toutes les
 *     WEB_SENSOR_PERIOD_S secondes (pirfc/tele/temp, pirfc/tele/hum) ;
 *   - l'état du poêle après chaque commande (pirfc/tele/etat).
 *
 * La page web (web/index.html, servie par web/serve.py) dialogue
 * directement avec le broker via WebSocket. Les mesures et l'état
 * sont aussi historisés dans mesures.csv (une ligne par minute et à
 * chaque changement d'état, purge au-delà de 24 h) pour le graphique
 * de la page. Boucle infinie : Ctrl+C pour arrêter.
 *
 * @return 0 en cas de succès, -1 si pigpiod ou le broker est
 *         injoignable.
 */
static int mode_web(void) {
  web_state_t st = {0, 1, 1, 0, "", -1, -1}; /* manuel, P1, vent 1, off */
  time_t next_measure = time(NULL);
  time_t next_hist = time(NULL); /* première ligne dès le départ */
  void (*old_sigint)(int);
  int was_connected = 0;

  printf("Pilotage web : broker MQTT %s:%d, mesures DHT11 toutes les "
         "%d s.\n",
         PIRFC_MQTT_HOST, PIRFC_MQTT_PORT, WEB_SENSOR_PERIOD_S);
  printf("Page web : http://<ip-du-pi>:8080 — Ctrl+C pour arrêter.\n");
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

  web_stop = 0;
  old_sigint = signal(SIGINT, web_sigint);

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
      char valeur[8];

      next_measure = time(NULL) + WEB_SENSOR_PERIOD_S;
      if (pirfc_dht11_read(&temp, &hum) == 0) {
        st.temp = temp;
        st.hum = hum;
        snprintf(valeur, sizeof(valeur), "%d", temp);
        pirfc_mqtt_publish(WEB_TELE_TEMP, valeur, 1);
        snprintf(valeur, sizeof(valeur), "%d", hum);
        pirfc_mqtt_publish(WEB_TELE_HUM, valeur, 1);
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

  signal(SIGINT, old_sigint);
  pirfc_mqtt_cleanup();
  pirfc_dht11_cleanup();
  pirfc_signal_cleanup();
  printf("Pilotage web terminé.\n");
  return 0;
}

/**
 * @brief Affiche le menu principal et lit le choix de l'utilisateur.
 *
 * @return Le numéro choisi, 0 pour quitter, -1 si la saisie est
 *         invalide (fin d'entrée traitée comme un choix de quitter).
 */
static int menu_choice(void) {
  int choice;
  int c;

  printf("\n");
  printf(
      "1 - Test radio : émission/réception de trames aléatoires "
      "(%d s)\n",
      MODE_RADIO_S);
  printf(
      "2 - Lecture DHT11 : température/humidité toutes les %d s "
      "(%d s)\n",
      MODE_DHT11_PERIOD_S, MODE_DHT11_S);
  printf(
      "3 - Réception : données utiles affichées et journalisées "
      "(%d s)\n",
      MODE_RX_S);
  printf("4 - Purge du journal des trames (%s)\n", LOG_PATH);
  printf("5 - Test émission trame MCZ\n");
  printf("6 - Pilotage web (MQTT)\n");
  printf("0 - Quitter\n");
  printf("Choix : ");
  fflush(stdout);

  if (scanf("%d", &choice) != 1) {
    if (feof(stdin)) {
      return 0; /* fin d'entrée : quitter proprement */
    }
    choice = -1;
  }
  do {
    c = getchar(); /* vider le reste de la ligne saisie */
  } while (c != '\n' && c != EOF);
  return choice;
}

int main(void) {
  char model[128];

  printf("%s v%s\n", PIRFC_NAME, PIRFC_VERSION);

  if (pirfc_get_board_model(model, sizeof(model)) == 0) {
    printf("Carte : %s\n", model);
  } else {
    printf("Carte : modèle inconnu (pas un Raspberry Pi ?)\n");
  }

  for (;;) {
    int choice = menu_choice();

    switch (choice) {
      case 1:
        mode_radio();
        break;
      case 2:
        mode_dht11();
        break;
      case 3:
        mode_reception();
        break;
      case 4:
        mode_purge();
        break;
      case 5:
        menu_mcz();
        break;
      case 6:
        mode_web();
        break;
      case 0:
        printf("Au revoir.\n");
        return EXIT_SUCCESS;
      default:
        printf("Choix invalide, recommencez.\n");
        break;
    }
  }
}
