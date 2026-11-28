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

/**
 * @brief Attend le nombre de microsecondes demandé.
 * @param[in] us  Durée d'attente, en microsecondes.
 */
static void sig_sleep_us(long us)
{
    struct timespec ts;

    ts.tv_sec = us / 1000000L;
    ts.tv_nsec = (us % 1000000L) * 1000L;
    nanosleep(&ts, NULL);
}

/**
 * @brief Ajoute une impulsion à l'onde en construction.
 *
 * Écrit une impulsion dans pulses[*count] : le GPIO passe au niveau
 * demandé pendant SIG_PULSE_US µs (le masque complémentaire efface le
 * niveau opposé, les autres GPIO ne sont pas touchés), puis incrémente
 * *count. Les impulsions sont construites en séquence : l'émission
 * complète est la concaténation des impulsions du tableau.
 *
 * @param[in,out] pulses  Tableau d'impulsions de l'onde.
 * @param[in,out] count   Nombre d'impulsions déjà écrites.
 * @param[in]     mask    Masque du GPIO émetteur (1 << gpio).
 * @param[in]     level   Niveau demandé : 1 = haut, 0 = bas.
 */
static void sig_emit(gpioPulse_t *pulses, int *count, uint32_t mask, int level)
{
    pulses[*count].gpioOn = level ? mask : 0;
    pulses[*count].gpioOff = level ? 0 : mask;
    pulses[*count].usDelay = SIG_PULSE_US;
    (*count)++;
}

/**
 * @brief Convertit un chiffre hexadécimal en valeur numérique.
 * @param[in] c  Caractère à convertir ('0'-'9', 'a'-'f', 'A'-'F').
 * @return Valeur 0 à 15, -1 si le caractère est invalide.
 */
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

/**
 * @brief Émet une trame radio encodée en Manchester sur le GPIO donné.
 *
 * Déroulement :
 *   1. connexion à pigpiod si nécessaire (paresseuse, partagée avec
 *      pirfc_signal_receive) ;
 *   2. validation de la trame hexa — 21 chiffres, préfixe « 0x »
 *      accepté — et conversion en 84 bits utiles, poids fort en
 *      premier ;
 *   3. construction de l'onde complète : SIG_REPEATS répétitions de
 *      la trame séparées par SIG_GAP_BITS bits à 0 ; chaque message
 *      = sync 011 puis 12 bits Manchester (1 = haut puis bas,
 *      0 = bas puis haut) ;
 *   4. émission par onde matérielle pigpio (DMA) puis attente de la
 *      fin de l'émission.
 *
 * Le timing est assuré par le matériel : aucune attente active en
 * espace utilisateur. La fonction bloque pendant toute l'émission
 * (~0,41 s) et remet le GPIO à 0 avant de rendre la main.
 *
 * @param[in] gpio       Numéro BCM du GPIO relié à l'émetteur.
 * @param[in] frame_hex  Trame utile au format hexa (21 chiffres).
 * @return 0 en cas de succès, -1 en cas d'erreur (trame invalide,
 *         pigpiod injoignable, échec de construction de l'onde).
 */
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

/* ---------------------------------------------------------------- */
/* Réception : décodage Manchester depuis les fronts captés         */
/* ---------------------------------------------------------------- */

#define RX_MAX_EDGES      8192 /* fronts captés par fenêtre de 250 ms */
#define RX_MAX_SYMBOLS    4096 /* symboles (demi-bits) par fenêtre */
#define RX_GAP_SLOTS      9    /* zéros du séparateur entre deux trames */
#define RX_SYNC_SLOTS     2    /* les deux « 1 » de la synchronisation 011 */
/* Ancre + syncs des messages 1 à 6 + données : 2 + 6×3 + 7×24 = 188 */
#define RX_FRAME_SYMBOLS  (RX_SYNC_SLOTS + 6 * 3 + SIG_MESSAGES * 2 * SIG_MSG_BITS)

/* Fronts capturés par le callback rx_edge pendant une fenêtre :
   horodatage (tick pigpiod, en µs) et niveau de chaque front, plus le
   nombre de fronts enregistrés. La soustraction non signée des ticks
   gère naturellement le débordement 32 bits (toutes les ~72 min). */
static volatile uint32_t rx_tick[RX_MAX_EDGES];
static volatile unsigned rx_level[RX_MAX_EDGES];
static volatile int rx_count;

/**
 * @brief Callback pigpiod : appelé à chaque front du GPIO récepteur.
 *
 * Stocke l'horodatage et le niveau du front dans rx_tick / rx_level,
 * pour décodage différé par rx_decode. Appelée depuis le thread du
 * callback de la bibliothèque : aucun verrou nécessaire, le décodage
 * ne démarre qu'après callback_cancel() (aucune écriture concurrente).
 * Les fronts sont ignorés une fois le tampon plein.
 *
 * @param[in] pi     Identifiant de connexion pigpiod (non utilisé).
 * @param[in] gpio   GPIO concerné (non utilisé).
 * @param[in] level  Niveau atteint par le front : 1 haut, 0 bas.
 * @param[in] tick   Horodatage pigpiod du front, en microsecondes.
 */
static void rx_edge(int pi, unsigned gpio, unsigned level, uint32_t tick)
{
    (void)pi;
    (void)gpio;
    if (rx_count < RX_MAX_EDGES) {
        rx_tick[rx_count] = tick;
        rx_level[rx_count] = level;
        rx_count++;
    }
}

/**
 * @brief Cherche et décode une trame valide dans la capture courante.
 *
 * Deux phases :
 *   1. conversion des fronts (rx_tick / rx_level) en flux de
 *      symboles : chaque niveau stable devient k symboles, k étant
 *      la durée arrondie en demi-bits de 415 µs. Les parasites plus
 *      courts qu'un demi-bit sont ignorés ; les silences longs
 *      (récepteur au repos entre deux émissions) sont plafonnés pour
 *      toujours présenter un séparateur exploitable ;
 *   2. balayage du flux : une ancre — au moins 9 zéros suivis de
 *      « 1 1 » (séparateur + sync 011) — amorce la trame, puis les
 *      7 messages sont décodés : 24 symboles chacun (paire « 01 » =
 *      0, paire « 10 » = 1), chacun des messages 1 à 6 devant être
 *      précédé de la sync « 0 1 1 ». Toute paire invalide ou sync
 *      manquante fait échouer la tentative et le balayage reprend à
 *      la position suivante.
 *
 * L'ancre ne peut pas apparaître dans les données : 9 zéros
 * consécutifs sont impossibles en Manchester.
 *
 * @param[out] bits  Les 84 bits utiles décodés (MSB en premier).
 * @return 0 si une trame complète est décodée, -1 sinon.
 */
static int rx_decode(int *bits)
{
    static int sym[RX_MAX_SYMBOLS]; /* niveau de chaque demi-bit */
    int nsym = 0;
    int i;
    int p;

    /* 1. Chaque niveau stable devient k symboles (k = durée arrondie
       au nombre de demi-bits de 415 µs). Les parasites plus courts
       qu'un demi-bit sont ignorés ; les silences longs (récepteur au
       repos) sont ramenés à un séparateur, ce qui préserve l'ancre. */
    for (i = 0; i + 1 < rx_count && nsym < RX_MAX_SYMBOLS - 32; i++) {
        uint32_t dur = rx_tick[i + 1] - rx_tick[i];
        unsigned lvl = rx_level[i];
        int k = (int)((dur + SIG_PULSE_US / 2) / SIG_PULSE_US);
        int j;

        if (k < 1) {
            continue;
        }
        if (k > 2 * RX_GAP_SLOTS) {
            k = 2 * RX_GAP_SLOTS; /* silence prolongé */
        }
        for (j = 0; j < k && nsym < RX_MAX_SYMBOLS; j++) {
            sym[nsym++] = (int)lvl;
        }
    }

    /* 2. Cherche l'ancre d'une trame : au moins 9 zéros (séparateur +
       « 0 » du sync) suivis de « 1 1 » (les deux « 1 » de la sync 011).
       La trame suit : 24 symboles de données, et avant chacun des 6
       messages suivants la synchronisation « 0 1 1 ». */
    for (p = 0; p + RX_FRAME_SYMBOLS <= nsym; p++) {
        int s = p + RX_SYNC_SLOTS;
        int msg;
        int ok = 1;

        if (sym[p] != 1 || sym[p + 1] != 1) {
            continue;
        }

        /* Compter les zéros qui précèdent l'ancre. */
        {
            int zeros = 0;
            int q = p - 1;

            while (q >= 0 && sym[q] == 0 && zeros < RX_GAP_SLOTS) {
                zeros++;
                q--;
            }
            if (zeros < RX_GAP_SLOTS) {
                continue;
            }
        }

        for (msg = 0; msg < SIG_MESSAGES && ok; msg++) {
            int b;

            if (msg > 0) {
                if (sym[s] == 0 && sym[s + 1] == 1 && sym[s + 2] == 1) {
                    s += 3; /* sync 011 du message suivant */
                } else {
                    ok = 0;
                    break;
                }
            }
            for (b = 0; b < SIG_MSG_BITS; b++) {
                int a = sym[s + 2 * b];
                int c = sym[s + 2 * b + 1];

                if (a == 0 && c == 1) {
                    bits[msg * SIG_MSG_BITS + b] = 0;
                } else if (a == 1 && c == 0) {
                    bits[msg * SIG_MSG_BITS + b] = 1;
                } else {
                    ok = 0; /* paire Manchester invalide */
                    break;
                }
            }
            if (ok) {
                s += 2 * SIG_MSG_BITS;
            }
        }
        if (ok) {
            return 0;
        }
    }
    return -1;
}

/**
 * @brief Reçoit une trame radio Manchester sur le GPIO donné.
 *
 * Écoute par fenêtres de 250 ms jusqu'au délai imparti. Chaque
 * fenêtre : enregistrement du callback rx_edge sur les deux fronts,
 * capture pendant la fenêtre, annulation du callback, puis tentative
 * de décodage par rx_decode. Une fenêtre couvre plusieurs
 * répétitions de la trame (une répétition dure ~82 ms) ; la première
 * trame valide décodée est convertie en 21 chiffres hexa et rendue à
 * l'appelant.
 *
 * @param[in]  gpio        Numéro BCM du GPIO relié au récepteur.
 * @param[out] frame_hex   Tampon de sortie : trame utile (21 chiffres).
 * @param[in]  size        Taille du tampon (au moins 22 octets).
 * @param[in]  timeout_ms  Délai d'écoute maximal, en millisecondes.
 * @return 0 en cas de succès (frame_hex rempli), -1 en cas d'erreur
 *         (pigpiod injoignable) ou de délai expiré sans trame valide.
 */
int pirfc_signal_receive(int gpio, char *frame_hex, unsigned size,
                         unsigned timeout_ms)
{
    static const char hexdigits[] = "0123456789ABCDEF";
    int bits[SIG_MESSAGES * SIG_MSG_BITS];
    unsigned waited = 0;

    if (frame_hex == NULL || size < SIG_MESSAGES * SIG_MSG_DIGITS + 1) {
        return -1;
    }

    if (g_sig_pi < 0) {
        g_sig_pi = pigpio_start(NULL, NULL);
        if (g_sig_pi < 0) {
            g_sig_pi = -1;
            return -1;
        }
    }

    set_mode(g_sig_pi, gpio, PI_INPUT);
    set_pull_up_down(g_sig_pi, gpio, PI_PUD_OFF);

    /* Capture par fenêtres de 250 ms jusqu'au délai demandé : une
       fenêtre contient plusieurs répétitions de la trame (82 ms). */
    while (waited < timeout_ms) {
        int cb;
        unsigned slice = timeout_ms - waited;

        if (slice > 250u) {
            slice = 250u;
        }

        rx_count = 0;
        cb = callback(g_sig_pi, gpio, EITHER_EDGE, rx_edge);
        if (cb < 0) {
            return -1;
        }
        sig_sleep_us((long)slice * 1000L);
        callback_cancel(cb);
        sig_sleep_us(2000); /* laisser le thread du callback finir */

        if (rx_decode(bits) == 0) {
            int d;

            for (d = 0; d < SIG_MESSAGES * SIG_MSG_DIGITS; d++) {
                int v = 0;
                int b;

                for (b = 0; b < 4; b++) {
                    v = (v << 1) | bits[d * 4 + b];
                }
                frame_hex[d] = hexdigits[v];
            }
            frame_hex[SIG_MESSAGES * SIG_MSG_DIGITS] = '\0';
            return 0;
        }
        waited += slice;
    }
    return -1; /* rien de valide capté pendant le délai imparti */
}

/**
 * @brief Termine l'accès à pigpiod pour l'émission et la réception.
 *
 * Ferme la connexion partagée par pirfc_signal_send et
 * pirfc_signal_receive ; un appel ultérieur à l'une de ces fonctions
 * la rouvrira automatiquement.
 */
void pirfc_signal_cleanup(void)
{
    if (g_sig_pi >= 0) {
        pigpio_stop(g_sig_pi);
        g_sig_pi = -1;
    }
}
