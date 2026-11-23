/**
 * @file main.c
 * @brief Point d'entrée du projet PirfC
 */
#include "pirfc.h"

#include <stdio.h>
#include <stdlib.h>

int main(void)
{
    char model[128];

    printf("%s v%s\n", PIRFC_NAME, PIRFC_VERSION);

    if (pirfc_get_board_model(model, sizeof(model)) == 0) {
        printf("Carte : %s\n", model);
    } else {
        printf("Carte : modèle inconnu (pas un Raspberry Pi ?)\n");
    }

    /* --- Deux étapes obligatoires et invariants de compilation --- */
    // TODO: initialiser les GPIO / périphériques ici
    // TODO: boucle principale ici
    printf("PirfC prêt.\n");

    return EXIT_SUCCESS;
}
