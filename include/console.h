/**
 * @file console.h
 * @brief Aides de saisie au clavier pour les menus interactifs.
 *
 * Ces fonctions lisent l'entrée standard ligne par ligne et
 * redemandent tant que la saisie est invalide. La fin d'entrée
 * (Ctrl+D, tube fermé) est traitée comme une annulation (-1 ou
 * false) pour que les menus quittent proprement en SSH.
 */
#ifndef CONSOLE_H
#define CONSOLE_H

#include <stdbool.h>

/**
 * @brief Lit un entier au clavier entre min et max.
 *
 * Redemande tant que la valeur est invalide ; -1 en cas de fin
 * d'entrée (annulation).
 *
 * @param[in] invite  Texte affiché avant la saisie.
 * @param[in] min     Borne inférieure acceptée.
 * @param[in] max     Borne supérieure acceptée.
 * @return La valeur saisie, -1 en cas d'annulation.
 */
int console_lire_entier(const char* invite, int min, int max);

/**
 * @brief Demande une confirmation o/n à l'utilisateur.
 *
 * @param[in] invite  Texte de la question.
 * @return true si la réponse est « o », false sinon.
 */
bool console_confirmer(const char* invite);

/**
 * @brief Lit le choix d'un sous-menu (une ligne, un entier).
 *
 * @return L'entier saisi, -1 si la ligne est invalide, 0 en cas de
 *         fin d'entrée.
 */
int console_lire_choix(void);

#endif /* CONSOLE_H */
