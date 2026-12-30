/**
 * @file modes_test.c
 * @brief Modes de test interactifs du menu PirfC (modes 1 à 5).
 *
 * Ces modes servent à valider le matériel depuis le menu interactif
 * (terminal local ou SSH) : test radio boucle directe, capteur DHT11,
 * réception seule, purge du journal et émission de trames MCZ.
 *
 * L'état n'est partagé entre les modes que par les constantes de
 * config.h (GPIO, délais, chemins) : chaque mode est autonome.
 */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "config.h"
#include "console.h"
#include "mcz_frame.h"
#include "modes_test.h"
#include "oled.h"
#include "pirfc.h"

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
int mode_radio(void) {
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
 * Premier exemple d'affichage OLED : chaque mesure (ou chaque échec de
 * lecture) est envoyée à l'écran par pirfc_oled_printf. Si l'écran
 * n'est pas présent, le mode continue sans affichage.
 *
 * @return 0 en cas de succès, -1 si pigpiod est injoignable.
 */
int mode_dht11(void) {
  time_t end = time(NULL) + MODE_DHT11_S;
  int oled_ok;

  if (pirfc_dht11_init() != 0) {
    fprintf(stderr,
            "Erreur : impossible de contacter pigpiod.\n"
            "Vérifiez qu'il est actif : sudo systemctl status pigpiod\n");
    return -1;
  }
  printf("DHT11 initialisé sur GPIO 4 : lecture pendant %d s.\n", MODE_DHT11_S);
  fflush(stdout);

  oled_ok = (pirfc_oled_init() == 0);
  if (oled_ok) {
    pirfc_oled_printf(0, "PirfC - DHT11");
  } else {
    printf("Écran OLED indisponible (adresse 0x%02X sur i2c-%d) : "
           "affichage ignoré.\n",
           OLED_I2C_ADDR, OLED_I2C_BUS);
  }
  fflush(stdout);

  while (time(NULL) < end) {
    int temp = 0;
    int hum = 0;

    if (pirfc_dht11_read(&temp, &hum) == 0) {
      printf("Température : %d °C   Humidité : %d %%\n", temp, hum);
      if (oled_ok) {
        pirfc_oled_printf(2, "Temp : %d °C", temp);
        pirfc_oled_printf(3, "Hum  : %d %%", hum);
      }
    } else {
      printf("Lecture DHT11 échouée, nouvel essai dans %d s.\n",
             MODE_DHT11_PERIOD_S);
      if (oled_ok) {
        pirfc_oled_printf(2, "Lecture DHT11 KO");
      }
    }
    fflush(stdout);
    sleep(remaining_s(end, MODE_DHT11_PERIOD_S));
  }
  pirfc_oled_cleanup();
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
int mode_reception(void) {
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
int mode_purge(void) {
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

/**
 * @brief Mode 5 : sous-menu de test d'émission de trames MCZ.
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
void menu_mcz(void) {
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

    choice = console_lire_choix();

    if (choice == 0) {
      break;
    }

    if (choice == 1) {
      /* Pilotage : MAN = allumage (trame identique à ON P1), AUTO =
         mode automatique (capturé avec ventilation en auto). */
      int mode = console_lire_entier("Pilotage (1 = MAN, 2 = AUTO)", 1, 2);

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
      int p = console_lire_entier("Puissance", 1, 5);
      int v;
      int on;

      if (p < 0) {
        printf("Commande annulée.\n");
        continue;
      }
      v = console_lire_entier("Ventilation", 1, 5);
      if (v < 0) {
        printf("Commande annulée.\n");
        continue;
      }
      on = console_lire_entier("Commande (1 = ON, 2 = OFF)", 1, 2);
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
      if (console_confirmer("Confirmer l'envoi")) {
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
