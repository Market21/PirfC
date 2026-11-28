/**
 * @file signal.c
 * @brief Émission d'une trame radio encodée en Manchester (via pigpiod)
 *
 * Protocole :
 *   - la trame est émise 5 fois ;
 *   - deux trames successives sont séparées par 9 bits à 0 ;
 *   - chaque trame contient 7 messages de 12 bits utiles, chacun
 *     encodé en Manchester (24 bits sur l'air) ;
 *   - chaque message est précédé de la synchronisation 011 ;
 *   - un demi-bit (impulsion élémentaire) dure 415 µs.
 *
 * Le niveau brut 1 correspond à la sortie GPIO haute (porteuse émise
 * par un module émetteur OOK actif à l'état haut), 0 à la sortie basse.
 */
#include "pirfc.h"

#include <pigpiod_if2.h>
#include <stdint.h>
#include <time.h>

/* --- Paramètres du protocole --- */
#define SIG_PULSE_US   415u /* durée d'un demi-bit / bit de synchronisation */
#define SIG_REPEATS    5    /* la trame est répétée 5 fois */
#define SIG_GAP_BITS   9    /* bits à 0 entre deux trames */
#define SIG_MESSAGES   7    /* messages par trame */
#define SIG_MSG_BITS   12   /* bits utiles par message (24 bits Manchester) */
#define SIG_MSG_DIGITS 3    /* chiffres hexa par message (12 bits) */

/* Bits de synchronisation précédant chaque message. */
static const int SIG_SYNC[3] = {0, 1, 1};

/* Impulsions au total : 5 × (7 × (3 + 24) + 9) = 990 */
#define SIG_MAX_PULSES \
    (SIG_REPEATS * (SIG_MESSAGES * (3 + 2 * SIG_MSG_BITS) + SIG_GAP_BITS))

static int g_sig_pi = -1; /* connexion pigpiod, réutilisée entre appels */

static void sig_sleep_us(long us)
{
    struct timespec ts;

    ts.tv_sec = us / 1000000L;
    ts.tv_nsec = (us % 1000000L) * 1000L;
    nanosleep(&ts, NULL);
}

/* Ajoute une impulsion : niveau haut ou bas pendant SIG_PULSE_US. */
static void sig_emit(gpioPulse_t *pulses, int *count, uint32_t mask, int level)
{
    pulses[*count].gpioOn = level ? mask : 0;
    pulses[*count].gpioOff = level ? 0 : mask;
    pulses[*count].usDelay = SIG_PULSE_US;
    (*count)++;
}

/* Valeur d'un chiffre hexa, -1 si le caractère est invalide. */
static int sig_hex_val(unsigned char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

int pirfc_signal_send(int gpio, const char *frame_hex)
{
    gpioPulse_t pulses[SIG_MAX_PULSES];
    int bits[SIG_MESSAGES * SIG_MSG_BITS];
    int npulses = 0;
    int ndigits = 0;
    int wave;
    int i;
    int msg;
    int rep;
    uint32_t mask;

    if (frame_hex == NULL) {
        return -1;
    }

    if (g_sig_pi < 0) {
        g_sig_pi = pigpio_start(NULL, NULL);
        if (g_sig_pi < 0) {
            g_sig_pi = -1;
            return -1;
        }
    }

    /* La trame contient 21 chiffres hexa (7 messages × 12 bits),
       préfixe « 0x » accepté, bits de poids fort en premier. */
    if (frame_hex[0] == '0' && (frame_hex[1] == 'x' || frame_hex[1] == 'X')) {
        frame_hex += 2;
    }
    while (frame_hex[ndigits] != '\0' &&
           ndigits < SIG_MESSAGES * SIG_MSG_DIGITS) {
        int v = sig_hex_val((unsigned char)frame_hex[ndigits]);
        int b;

        if (v < 0) {
            return -1;
        }
        for (b = 0; b < 4; b++) {
            bits[ndigits * 4 + b] = (v >> (3 - b)) & 1;
        }
        ndigits++;
    }
    if (frame_hex[ndigits] != '\0' ||
        ndigits != SIG_MESSAGES * SIG_MSG_DIGITS) {
        return -1; /* trame trop longue, trop courte ou non hexa */
    }

    /* Construction de l'onde pour une émission complète :
       5 trames, 7 messages chacune, séparateur 9 × 0 entre trames. */
    mask = 1u << gpio;
    for (rep = 0; rep < SIG_REPEATS; rep++) {
        if (rep > 0) {
            for (i = 0; i < SIG_GAP_BITS; i++) {
                sig_emit(pulses, &npulses, mask, 0);
            }
        }
        for (msg = 0; msg < SIG_MESSAGES; msg++) {
            /* Synchronisation : 3 bits bruts « 011 ». */
            for (i = 0; i < 3; i++) {
                sig_emit(pulses, &npulses, mask, SIG_SYNC[i]);
            }
            /* Manchester (IEEE 802.3) : 1 = haut puis bas,
               0 = bas puis haut ; chaque demi-période dure 415 µs. */
            for (i = 0; i < SIG_MSG_BITS; i++) {
                int bit = bits[msg * SIG_MSG_BITS + i];

                sig_emit(pulses, &npulses, mask, bit);
                sig_emit(pulses, &npulses, mask, !bit);
            }
        }
    }

    /* Émission : pigpiod exécute l'onde avec un timing matériel
       (DMA), indépendant de l'ordonnanceur Linux. */
    set_mode(g_sig_pi, gpio, PI_OUTPUT);
    gpio_write(g_sig_pi, gpio, 0);
    if (wave_add_generic(g_sig_pi, npulses, pulses) < 0) {
        wave_clear(g_sig_pi);
        return -1;
    }
    wave = wave_create(g_sig_pi);
    if (wave < 0) {
        wave_clear(g_sig_pi);
        return -1;
    }
    if (wave_send_once(g_sig_pi, wave) < 0) {
        wave_delete(g_sig_pi, wave);
        return -1;
    }

    /* L'émission est asynchrone : attendre qu'elle soit terminée
       (durée totale ~0,41 s) avant de rendre la main. */
    while (wave_tx_busy(g_sig_pi)) {
        sig_sleep_us(5000);
    }
    wave_delete(g_sig_pi, wave);
    gpio_write(g_sig_pi, gpio, 0);
    return 0;
}

void pirfc_signal_cleanup(void)
{
    if (g_sig_pi >= 0) {
        pigpio_stop(g_sig_pi);
        g_sig_pi = -1;
    }
}
