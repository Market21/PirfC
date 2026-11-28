/**
 * @file main.c
 * @brief Point d'entrée du projet PirfC
 */
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#include "pirfc.h"

/* Période d'affichage : le DHT11 exige au moins 1 s entre deux mesures. */
#define DHT11_PERIOD_S 1

int main(void) {
  char model[128];

  printf("%s v%s\n", PIRFC_NAME, PIRFC_VERSION);

  if (pirfc_get_board_model(model, sizeof(model)) == 0) {
    printf("Carte : %s\n", model);
  } else {
    printf("Carte : modèle inconnu (pas un Raspberry Pi ?)\n");
  }

  /* Initialisation des GPIO / périphériques : DHT11 sur GPIO 4. */
  if (pirfc_dht11_init() != 0) {
    fprintf(stderr,
            "Erreur : impossible de contacter pigpiod.\n"
            "Vérifiez qu'il est actif : sudo systemctl status pigpiod\n");
    return EXIT_FAILURE;
  }
  printf("DHT11 initialisé sur GPIO 4 (Ctrl+C pour arrêter).\n");

  /* Boucle principale : lecture et affichage toutes les 2 secondes. */
  for (int i = 0; i < 500;
       i++) {  // Limit the number of iterations for demonstration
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

  /* Non atteint : la boucle est infinie. */
  pirfc_dht11_cleanup();
  return EXIT_SUCCESS;
}
