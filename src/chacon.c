/**
 * @file chacon.c
 * @brief Émission radio pour les prises Chacon 54655 (RSL3660R-F).
 *
 * Ces prises (set 54655 : 3 prises + télécommande RSL366T) n'ont pas
 * de mode apprentissage : leur adresse est fixée par les sélecteurs
 * au dos de la prise — un groupe (A à D) et un canal (1 à 4). Le
 * protocole est celui documenté par le pilote « rsl366 » de pilight
 * (implémentation de référence pour la RSL366T) :
 *
 *   - une trame = 12 symboles de 4 impulsions puis un verrou ;
 *   - un symbole 0 = porteuse T, silence 3T, porteuse 3T, silence T ;
 *   - un symbole 1 = porteuse T, silence 3T, porteuse T, silence 3T ;
 *   - T = 385 µs (3T = 1155 µs) : valeur médiane de la fenêtre de
 *     mesure de la RSL366T (375-395 µs selon pilight), vérifiée sur
 *     une prise du set 54655 — la valeur d'émission de pilight
 *     (480 µs) est refusée par son décodeur ;
 *   - symboles 0 à 3 : le groupe en one-hot (A = 1000, B = 0100,
 *     C = 0010, D = 0001) ;
 *   - symboles 4 à 7 : le canal en one-hot (1 = 1000 ... 4 = 0001) ;
 *   - symboles 8 à 10 : toujours 0 ;
 *   - symbole 11 : 0 pour allumer, 1 pour éteindre ;
 *   - verrou : porteuse T puis silence ~13 ms ;
 *   - la trame est émise 10 fois d'affilée (~0,5 s).
 *
 * Comme pour le poêle, l'émission passe par une onde matérielle
 * pigpio : le timing est exact même sur l'ARMv6, sans droit root et
 * sans bibliothèque externe.
 */
#include "chacon.h"

#include <pigpiod_if2.h>
#include <stdio.h>
#include <time.h>

/* --- Paramètres du protocole (constantes documentées) --- */

#define CH_T_US      385u   /* durée élémentaire T (vérifiée sur prise) */
#define CH_LONG_T    3u     /* silence long = 3T */
#define CH_SYMBOLES  12     /* symboles par trame */
#define CH_GAP_US    13000u /* verrou : silence entre trames */
#define CH_REPEATS   10     /* trames émises par commande */

/* 12 symboles x 4 impulsions + verrou = 50 impulsions par trame. */
#define CH_MAX_PULSES (CH_REPEATS * (CH_SYMBOLES * 4 + 2))

static int g_ch_pi = -1; /* connexion pigpiod, réutilisée entre appels */

/**
 * @brief Attend le nombre de microsecondes demandé.
 * @param[in] us  Durée d'attente, en microsecondes.
 */
static void ch_sleep_us(long us) {
  struct timespec ts;

  ts.tv_sec = us / 1000000L;
  ts.tv_nsec = (us % 1000000L) * 1000L;
  nanosleep(&ts, NULL);
}

/**
 * @brief Ajoute une impulsion radio : porteuse puis silence.
 *
 * @param[in,out] pulses      Tableau d'impulsions de l'onde.
 * @param[in,out] n            Nombre d'impulsions déjà écrites.
 * @param[in]     mask         Masque du GPIO émetteur (1 << gpio).
 * @param[in]     porteuse_us  Durée de porteuse (niveau haut), en µs.
 * @param[in]     silence_us   Durée de silence (niveau bas), en µs.
 */
static void ch_emit(gpioPulse_t *pulses, int *n, uint32_t mask,
                    unsigned porteuse_us, unsigned silence_us) {
  pulses[*n].gpioOn = mask;
  pulses[*n].gpioOff = 0;
  pulses[*n].usDelay = porteuse_us;
  (*n)++;
  pulses[*n].gpioOn = 0;
  pulses[*n].gpioOff = mask;
  pulses[*n].usDelay = silence_us;
  (*n)++;
}

/**
 * @brief Ajoute le symbole 0 ou 1 du protocole (4 impulsions).
 *
 * Symbole 0 = porteuse T, silence 3T, porteuse 3T, silence T.
 * Symbole 1 = porteuse T, silence 3T, porteuse T, silence 3T.
 *
 * @param[in,out] pulses  Tableau d'impulsions de l'onde.
 * @param[in,out] n       Nombre d'impulsions déjà écrites.
 * @param[in]     mask    Masque du GPIO émetteur.
 * @param[in]     bit     Symbole à émettre : 0 ou 1.
 * @param[in]     t_us    Durée élémentaire T, en µs.
 */
static void ch_symbole(gpioPulse_t *pulses, int *n, uint32_t mask, int bit,
                       unsigned t_us) {
  ch_emit(pulses, n, mask, t_us, CH_LONG_T * t_us);
  if (bit != 0) {
    ch_emit(pulses, n, mask, t_us, CH_LONG_T * t_us);
  } else {
    ch_emit(pulses, n, mask, CH_LONG_T * t_us, t_us);
  }
}

/**
 * @brief Construit et émet l'onde d'une commande, à la durée T donnée.
 *
 * Les 12 symboles (groupe, canal, état) sont émis CH_REPEATS fois,
 * chaque trame terminée par le verrou (porteuse T puis long silence).
 *
 * @param[in] gpio     Numéro BCM du GPIO relié à l'émetteur.
 * @param[in] symboles Les 12 symboles de la commande.
 * @param[in] t_us     Durée élémentaire T, en µs.
 * @return 0 en cas de succès, -1 en cas d'erreur.
 */
static int ch_envoyer_symboles(int gpio, const int *symboles,
                               unsigned t_us) {
  gpioPulse_t pulses[CH_MAX_PULSES];
  uint32_t mask;
  int npulses = 0;
  int wave;
  int rep;
  int s;

  if (g_ch_pi < 0) {
    g_ch_pi = pigpio_start(NULL, NULL);
    if (g_ch_pi < 0) {
      g_ch_pi = -1;
      return -1;
    }
  }

  mask = 1u << gpio;
  for (rep = 0; rep < CH_REPEATS; rep++) {
    for (s = 0; s < CH_SYMBOLES; s++) {
      ch_symbole(pulses, &npulses, mask, symboles[s], t_us);
    }
    ch_emit(pulses, &npulses, mask, t_us, CH_GAP_US);
  }

  /* Émission : pigpiod exécute l'onde avec un timing matériel (DMA),
     indépendant de l'ordonnanceur Linux. */
  set_mode(g_ch_pi, gpio, PI_OUTPUT);
  gpio_write(g_ch_pi, gpio, 0);
  if (wave_add_generic(g_ch_pi, npulses, pulses) < 0) {
    wave_clear(g_ch_pi);
    return -1;
  }
  wave = wave_create(g_ch_pi);
  if (wave < 0) {
    wave_clear(g_ch_pi);
    return -1;
  }
  if (wave_send_once(g_ch_pi, wave) < 0) {
    wave_delete(g_ch_pi, wave);
    return -1;
  }

  /* L'émission est asynchrone : attendre qu'elle soit terminée
     (~0,6 s) avant de rendre la main. */
  while (wave_tx_busy(g_ch_pi)) {
    ch_sleep_us(5000);
  }
  wave_delete(g_ch_pi, wave);
  gpio_write(g_ch_pi, gpio, 0);
  return 0;
}

int pirfc_chacon_send(int gpio, int groupe, int canal, int on) {
  int symboles[CH_SYMBOLES] = {0};

  if (groupe < 1 || groupe > CHACON_GROUPES || canal < 1 ||
      canal > CHACON_CANAUX) {
    return -1;
  }

  /* Adresse en one-hot : groupe sur les symboles 0-3, canal sur 4-7 ;
     état sur le symbole 11 (0 = allumage, 1 = extinction). */
  symboles[groupe - 1] = 1;
  symboles[3 + canal] = 1;
  symboles[CH_SYMBOLES - 1] = on ? 0 : 1;
  return ch_envoyer_symboles(gpio, symboles, CH_T_US);
}

int pirfc_chacon_scan(int gpio) {
  /* Durées T candidates : la valeur vérifiée sur une prise du set
     54655 (385 µs, fenêtre de mesure de la RSL366T), puis la valeur
     d'émission de l'implémentation de référence pilight (480 µs) pour
     d'éventuelles autres prises de la même famille. */
  static const unsigned t_variants[] = {385, 480};
  unsigned nvariantes = sizeof(t_variants) / sizeof(t_variants[0]);
  int test = 0;
  unsigned t;
  int g;
  int c;

  printf("Balayage Chacon 54655/RSL366T : %d symboles x%d, %u durees "
         "T candidates (%u µs et %u µs).\n",
         CH_SYMBOLES, CH_REPEATS, nvariantes, t_variants[0],
         t_variants[nvariantes - 1]);
  printf("Chaque T : 16 adresses (groupe A-D x canal 1-4), une commande "
         "ON puis OFF par test.\n");
  printf("Surveille la prise : note la duree T et le numero du test "
         "qui la font cliquer deux fois.\n\n");
  fflush(stdout);

  for (t = 0; t < nvariantes; t++) {
    printf("--- T = %u µs ---\n", t_variants[t]);
    fflush(stdout);
    for (g = 1; g <= CHACON_GROUPES; g++) {
      for (c = 1; c <= CHACON_CANAUX; c++) {
        int symboles[CH_SYMBOLES] = {0};

        test++;
        symboles[g - 1] = 1;
        symboles[3 + c] = 1;

        printf("Test %2d : T=%u  groupe %c canal %d -> ON\n", test,
               t_variants[t], 'A' + g - 1, c);
        fflush(stdout);
        if (ch_envoyer_symboles(gpio, symboles, t_variants[t]) != 0) {
          fprintf(stderr, "Emission impossible (pigpiod ?).\n");
          return -1;
        }
        ch_sleep_us(800000);

        symboles[CH_SYMBOLES - 1] = 1; /* symbole d'extinction */
        printf("Test %2d : T=%u  groupe %c canal %d -> OFF\n", test,
               t_variants[t], 'A' + g - 1, c);
        fflush(stdout);
        if (ch_envoyer_symboles(gpio, symboles, t_variants[t]) != 0) {
          fprintf(stderr, "Emission impossible (pigpiod ?).\n");
          return -1;
        }
        ch_sleep_us(800000);
      }
    }
  }

  printf("\nBalayage termine : %d tests. La prise reste eteinte ; ses "
         "parametres sont la duree T et l'adresse du test qui l'a fait "
         "cliquer.\n",
         test);
  return 0;
}
