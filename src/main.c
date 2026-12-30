/**
 * @file main.c
 * @brief Point d'entrée et menu principal de PirfC.
 *
 * Sans argument, le programme présente le menu interactif (terminal
 * local ou SSH) : tests matériels, journal, émission MCZ et pilotage
 * web. Avec l'argument « web », il lance directement le mode 6
 * (pilotage web) — c'est la forme utilisée par le service systemd
 * pirfc.service au démarrage du Raspberry Pi. Avec « chacon », il
 * pilote les prises Chacon (balayage des adresses, commande).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "chacon.h"
#include "config.h"
#include "mode_web.h"
#include "modes_test.h"
#include "pirfc.h"

/* Usage en cas d'argument inconnu. */
static void usage(void) {
  fprintf(stderr, "Usage : pirfc [web|chacon ...]\n");
  fprintf(stderr, "  sans argument : menu interactif\n");
  fprintf(stderr, "  web           : pilotage web (mode 6)\n");
  fprintf(stderr, "  chacon scan   : balayage des 16 adresses d'une prise\n");
  fprintf(stderr, "  chacon on|off [groupe 1-4] [canal 1-4]\n");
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

/**
 * @brief Sous-commande « chacon » : pilotage des prises Chacon.
 *
 *   pirfc chacon scan              balayage des 16 adresses possibles
 *                                  (une commande ON puis OFF par test)
 *   pirfc chacon on | off          commande directe
 *
 * Le groupe et le canal par défaut viennent de config.h (CHACON_GROUPE,
 * CHACON_CANAL) ; les arguments facultatifs (dans cet ordre) permettent
 * de viser une autre prise.
 *
 * @return EXIT_SUCCESS si l'émission a eu lieu, EXIT_FAILURE sinon.
 */
static int pirfc_main_chacon(int argc, char* argv[]) {
  const char* cmd = argc > 2 ? argv[2] : NULL;
  int groupe = CHACON_GROUPE;
  int canal = CHACON_CANAL;
  int ok = -1;

  /* Surcharges facultatives, dans l'ordre : groupe, canal. */
  if (argc > 3) {
    groupe = atoi(argv[3]);
  }
  if (argc > 4) {
    canal = atoi(argv[4]);
  }

  if (cmd == NULL) {
    usage();
    return EXIT_FAILURE;
  }
  if (strcmp(cmd, "scan") == 0) {
    ok = pirfc_chacon_scan(TX_GPIO);
  } else if (strcmp(cmd, "on") == 0) {
    ok = pirfc_chacon_send(TX_GPIO, groupe, canal, 1);
  } else if (strcmp(cmd, "off") == 0) {
    ok = pirfc_chacon_send(TX_GPIO, groupe, canal, 0);
  } else {
    usage();
    return EXIT_FAILURE;
  }
  return ok == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}

int main(int argc, char* argv[]) {
  char model[128];

  /* Lancement direct d'un mode (utilisé par le service systemd). */
  if (argc > 1) {
    if (strcmp(argv[1], "web") == 0) {
      return mode_web() == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    if (strcmp(argv[1], "chacon") == 0) {
      return pirfc_main_chacon(argc, argv);
    }
    usage();
    return EXIT_FAILURE;
  }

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
