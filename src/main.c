/**
 * @file main.c
 * @brief Point d'entrée du projet PirfC
 */
#include "pirfc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* GPIO du test radio : émission sur GPIO 17, réception sur GPIO 27. */
#define TX_GPIO 17 /* broche physique 11 */
#define RX_GPIO 27 /* broche physique 13 */

/* Trame de test : 7 messages de 12 bits utiles = 21 chiffres hexa. */
#define TEST_FRAME "ABC123DEF456789012345"

/* Délais du test radio. */
#define TX_PERIOD_S  3   /* pause entre deux émissions */
#define RX_TIMEOUT_MS 2000 /* durée d'une écoute du récepteur */

/* Journal des trames reçues (relatif au répertoire d'exécution). */
#define LOG_PATH "trames.log"

int main(void) {
  char model[128];
  pid_t pid;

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
  printf("Boucle directe : relier GPIO %d à GPIO %d, masse commune.\n",
         TX_GPIO, RX_GPIO);
  fflush(stdout);

  /* L'émission (0,41 s) et l'écoute doivent se chevaucher : on sépare
     en deux processus. Le fork a lieu avant toute connexion pigpiod,
     chaque processus ouvre donc la sienne. */
  pid = fork();
  if (pid < 0) {
    perror("fork");
    return EXIT_FAILURE;
  }

  if (pid == 0) {
    /* --- Processus récepteur : écoute en boucle ------------------- */
    char received[22];
    unsigned listen_nr = 0;

    for (;;) {
      if (pirfc_signal_receive(RX_GPIO, received, sizeof(received),
                               RX_TIMEOUT_MS) == 0) {
        if (strcmp(received, TEST_FRAME) == 0) {
          printf("Réception %u : %s (trame identique)\n", listen_nr,
                 received);
        } else {
          printf("Réception %u : %s (TRAME DIFFÉRENTE DE L'ATTENDUE)\n",
                 listen_nr, received);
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

  /* --- Processus émetteur : une trame toutes les TX_PERIOD_S ------- */
  for (;;) {
    if (pirfc_signal_send(TX_GPIO, TEST_FRAME) != 0) {
      fprintf(stderr, "Émission impossible (pigpiod ? format ?)\n");
      return EXIT_FAILURE;
    }
    printf("Trame émise : %s\n", TEST_FRAME);
    fflush(stdout);
    sleep(TX_PERIOD_S);
  }
}
