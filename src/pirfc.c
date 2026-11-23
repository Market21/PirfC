/**
 * @file pirfc.c
 * @brief Implémentation des fonctions utilitaires du projet PirfC
 */
#include "pirfc.h"

#include <stdio.h>
#include <string.h>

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
