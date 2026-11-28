/**
 * @file pirfc.c
 * @brief Implémentation des fonctions utilitaires du projet PirfC
 */
#include "pirfc.h"

#include <pigpiod_if2.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

int pirfc_get_board_model(char *buf, unsigned size)
{
    FILE *f;

    if (buf == NULL || size == 0) {
        return -1;
    }

    /* Le modèle de carte est exposé par le noyau via le device tree,
       indépendamment de la distribution : présent aussi bien sous
       Raspberry Pi OS que sous DietPi. */
    f = fopen("/proc/device-tree/model", "r");
    if (f == NULL) {
        return -1;
    }

    if (fgets(buf, (int)size, f) == NULL) {
        fclose(f);
        return -1;
    }
    fclose(f);

    /* Le fichier se termine par un octet nul, pas par un '\n' :
       on nettoie tout caractère nul ou retour à la ligne final. */
    size_t len = strlen(buf);
    while (len > 0 && (buf[len - 1] == '\n' || buf[len - 1] == '\0')) {
        buf[--len] = '\0';
    }

    return 0;
}

/* ---------------------------------------------------------------- */
/* DHT11 : capteur de température / humidité sur GPIO 4             */
/* ---------------------------------------------------------------- */

#define DHT11_GPIO      4     /* BCM GPIO 4 = broche physique 7 */
#define DHT11_START_US  20000 /* impulsion de démarrage : >= 18 ms */
#define DHT11_WAIT_US   6000  /* durée d'une trame complète : ~4 ms */
#define DHT11_MAX_EDGES 100

static int g_pi = -1; /* identifiant de connexion au daemon pigpiod */

/* Fronts collectés par le callback pendant la lecture d'une trame. */
static volatile uint32_t g_edge_tick[DHT11_MAX_EDGES];
static volatile unsigned g_edge_level[DHT11_MAX_EDGES];
static volatile int g_edge_count;

static void dht11_edge(int pi, unsigned gpio, unsigned level, uint32_t tick)
{
    (void)pi;
    (void)gpio;
    if (g_edge_count < DHT11_MAX_EDGES) {
        g_edge_tick[g_edge_count] = tick;
        g_edge_level[g_edge_count] = level;
        g_edge_count++;
    }
}

/* Attente en microsecondes (utilisé aussi pendant l'impulsion de départ). */
static void sleep_us(long us)
{
    struct timespec ts;

    ts.tv_sec = us / 1000000L;
    ts.tv_nsec = (us % 1000000L) * 1000L;
    nanosleep(&ts, NULL);
}

int pirfc_dht11_init(void)
{
    if (g_pi >= 0) {
        return 0; /* déjà initialisé */
    }

    g_pi = pigpio_start(NULL, NULL);
    if (g_pi < 0) {
        g_pi = -1;
        return -1;
    }

    set_mode(g_pi, DHT11_GPIO, PI_INPUT);
    set_pull_up_down(g_pi, DHT11_GPIO, PI_PUD_UP);
    return 0;
}

void pirfc_dht11_cleanup(void)
{
    if (g_pi >= 0) {
        pigpio_stop(g_pi);
        g_pi = -1;
    }
}

int pirfc_dht11_read(int *temp, int *hum)
{
    unsigned char data[5] = {0, 0, 0, 0, 0};
    int nbits = 0;
    int in_frame = 0;
    int cb;
    int i;
    int n;

    if (g_pi < 0 || temp == NULL || hum == NULL) {
        return -1;
    }

    g_edge_count = 0;
    cb = callback(g_pi, DHT11_GPIO, EITHER_EDGE, dht11_edge);
    if (cb < 0) {
        return -1;
    }

    /* Départ de la mesure : broche en sortie à 0 pendant au moins 18 ms,
       puis relâchée en entrée. Le DHT11 répond alors par sa trame
       de 40 bits codée par des impulsions de 26 µs (0) ou 70 µs (1). */
    set_mode(g_pi, DHT11_GPIO, PI_OUTPUT);
    gpio_write(g_pi, DHT11_GPIO, 0);
    sleep_us(DHT11_START_US);
    set_mode(g_pi, DHT11_GPIO, PI_INPUT);
    set_pull_up_down(g_pi, DHT11_GPIO, PI_PUD_UP);
    sleep_us(DHT11_WAIT_US);

    callback_cancel(cb);
    sleep_us(1000); /* laisser le thread du callback se terminer */

    n = g_edge_count;

    /* Décodage : après nos propres changements de mode, le capteur
       émet une réponse « bas ~80 µs puis haut ~80 µs », puis 40 bits.
       La durée de chaque crête haute code le bit : ~26 µs -> 0,
       ~70 µs -> 1. Les horodatages (ticks pigpiod, en µs) sont
       comparés par soustraction : le débordement 32 bits est géré
       naturellement par l'arithmétique non signée. */
    for (i = 0; i + 2 < n && nbits < 40; i++) {
        uint32_t dur = g_edge_tick[i + 1] - g_edge_tick[i];
        unsigned lvl = g_edge_level[i];

        if (!in_frame) {
            /* Chercher la réponse : bas ~80 µs suivi de haut ~80 µs. */
            if (lvl == 0 && dur > 40 && dur < 110 &&
                g_edge_level[i + 1] == 1) {
                uint32_t high = g_edge_tick[i + 2] - g_edge_tick[i + 1];

                if (high > 40 && high < 110) {
                    in_frame = 1;
                    i += 2; /* sauter aussi la crête haute de réponse */
                }
            }
        } else if (lvl == 1 && dur > 15 && dur < 110) {
            /* Crête haute d'un bit : ~26 µs = 0, ~70 µs = 1. */
            data[nbits / 8] = (unsigned char)((data[nbits / 8] << 1) |
                                             (dur > 50));
            nbits++;
        }
    }

    if (nbits != 40) {
        return -1; /* trame incomplète : capteur absent ou parasite */
    }
    if (data[4] != (unsigned char)((data[0] + data[1] + data[2] +
                                     data[3]) & 0xFF)) {
        return -1; /* checksum incorrect */
    }

    *hum = data[0];
    *temp = data[2];
    return 0;
}
