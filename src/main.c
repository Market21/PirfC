/**
 * @file main.c
 * @brief Point d'entrée du projet PirfC
 */
#include "pirfc.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* GPIO du test radio : émission sur GPIO 17, réception sur GPIO 27. */
#define TX_GPIO 17 /* broche physique 11 */
#define RX_GPIO 27 /* broche physique 13 */

/* Délais du test radio. */
#define TX_PERIOD_S  3   /* pause entre deux émissions */
#define RX_TIMEOUT_MS 2000 /* durée d'une écoute du récepteur */

/* Journal des trames reçues (relatif au répertoire d'exécution). */
#define LOG_PATH "trames.log"

/* Longueur d'une trame utile : 7 messages de 12 bits = 21 chiffres. */
#define FRAME_DIGITS 21
#define FRAME_BUF_SIZE (FRAME_DIGITS + 1)

/* Récupère la dernière trame attendue présente dans le tube (une par
   émission, publiée par le processus émetteur avant d'émettre).
   Retourne 0 si une trame est disponible, -1 sinon. */
static int expected_from_pipe(int fd, char *out) {
  char buf[512];
  char *last = NULL;
  char *line;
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

int main(void) {
  char model[128];
  pid_t pid;
  int pipe_fd[2];

  printf("%s v%s\n", PIRFC_NAME, PIRFC_VERSION);

  if (pirfc_get_board_model(model, sizeof(model)) == 0) {
    printf("Carte : %s\n", model);
  } else {
    printf("Carte : modèle inconnu (pas un Raspberry Pi ?)\n");
  }

  /* --- Gestion du DHT11 désactivée pour le test radio ------------- */
  /* Réactiver ce bloc (et retirer le test radio) pour revenir à la
     lecture température / humidité sur GPIO 4. */
#if 0
  /* Période d'affichage : le DHT11 exige au moins 1 s entre deux mesures. */
#define DHT11_PERIOD_S 1
  if (pirfc_dht11_init() != 0) {
    fprintf(stderr,
            "Erreur : impossible de contacter pigpiod.\n"
            "Vérifiez qu'il est actif : sudo systemctl status pigpiod\n");
    return EXIT_FAILURE;
  }
  printf("DHT11 initialisé sur GPIO 4 (Ctrl+C pour arrêter).\n");

  for (int i = 0; i < 500; i++) {
    int temp = 0;
    int hum = 0;

    if (pirfc_dht11_read(&temp, &hum) == 0) {
      printf("Température : %d °C   Humidité : %d %%\n", temp, hum);
      fflush(stdout);
    } else {
      printf("Lecture DHT11 échouée, nouvel essai dans %d s.\n",
             DHT11_PERIOD_S);
      fflush(stdout);
    }
    sleep(DHT11_PERIOD_S);
  }
  pirfc_dht11_cleanup();
#endif
  /* ---------------------------------------------------------------- */

  printf("Test radio : émission GPIO %d, réception GPIO %d (Ctrl+C pour "
         "arrêter).\n", TX_GPIO, RX_GPIO);
  printf("Trames aléatoires, comparées via un tube. Boucle directe : "
         "relier GPIO %d à GPIO %d, masse commune.\n", TX_GPIO, RX_GPIO);
  fflush(stdout);

  /* Tube émetteur -> récepteur : transporte la trame attendue.
     L'émission (0,41 s) et l'écoute devant se chevaucher, le fork a
     lieu avant toute connexion pigpiod : chaque processus ouvre la
     sienne. */
  if (pipe(pipe_fd) != 0) {
    perror("pipe");
    return EXIT_FAILURE;
  }

  pid = fork();
  if (pid < 0) {
    perror("fork");
    return EXIT_FAILURE;
  }

  if (pid == 0) {
    /* --- Processus récepteur : écoute en boucle ------------------- */
    char received[FRAME_BUF_SIZE];
    char expected[FRAME_BUF_SIZE] = "";
    unsigned listen_nr = 0;

    close(pipe_fd[1]); /* écriture inutile côté récepteur */
    fcntl(pipe_fd[0], F_SETFL, O_NONBLOCK);

    for (;;) {
      if (pirfc_signal_receive(RX_GPIO, received, sizeof(received),
                               RX_TIMEOUT_MS) == 0) {
        int cmp = -1; /* -1 inconnue, 0 identique, 1 différente */

        if (expected_from_pipe(pipe_fd[0], expected) == 0) {
          cmp = (strcmp(received, expected) == 0) ? 0 : 1;
        }
        if (cmp == 0) {
          printf("Réception %u : %s (identique à l'émission)\n",
                 listen_nr, received);
        } else if (cmp == 1) {
          printf("Réception %u : %s (attendue : %s)\n", listen_nr,
                 received, expected);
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
  }

  /* --- Processus émetteur : trame aléatoire toutes les 3 s -------- */
  close(pipe_fd[0]); /* lecture inutile côté émetteur */

  for (;;) {
    char frame[FRAME_BUF_SIZE];

    if (pirfc_outils_random_frame(frame, sizeof(frame)) != 0) {
      fprintf(stderr, "Génération aléatoire impossible.\n");
      return EXIT_FAILURE;
    }
    /* Publier la trame attendue AVANT d'émettre : le récepteur vide le
       tube une fois la trame décodée et garde la dernière publiée. */
    if (write(pipe_fd[1], frame, FRAME_DIGITS) != FRAME_DIGITS ||
        write(pipe_fd[1], "\n", 1) != 1) {
      fprintf(stderr, "Tube indisponible.\n");
      return EXIT_FAILURE;
    }
    if (pirfc_signal_send(TX_GPIO, frame) != 0) {
      fprintf(stderr, "Émission impossible (pigpiod ? format ?)\n");
      return EXIT_FAILURE;
    }
    printf("Trame émise : %s\n", frame);
    fflush(stdout);
    sleep(TX_PERIOD_S);
  }
}
