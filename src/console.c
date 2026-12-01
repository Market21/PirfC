/**
 * @file console.c
 * @brief Implémentation des aides de saisie au clavier.
 *
 * La saisie se fait toujours ligne par ligne : après une valeur
 * lue par scanf, le reste de la ligne est vidé pour que la lecture
 * suivante commence sur une ligne propre.
 */
#include <stdio.h>

#include "console.h"

/* Vide le reste de la ligne courante sur l'entrée standard. */
static void flush_ligne(void) {
  int c;
  do {
    c = getchar();
  } while (c != '\n' && c != EOF);
}

int console_lire_entier(const char* invite, int min, int max) {
  int v;

  for (;;) {
    printf("%s (%d-%d) : ", invite, min, max);
    fflush(stdout);
    if (scanf("%d", &v) == 1) {
      flush_ligne();
      if (v >= min && v <= max) {
        return v;
      }
    } else {
      if (feof(stdin)) {
        flush_ligne();
        return -1; /* annulation */
      }
      flush_ligne();
    }
    printf("Valeur invalide, recommencez.\n");
  }
}

bool console_confirmer(const char* invite) {
  int c;

  printf("%s (o/n) : ", invite);
  fflush(stdout);
  c = getchar();
  if (c == EOF) {
    return false;
  }
  flush_ligne();
  return (c == 'o' || c == 'O');
}

int console_lire_choix(void) {
  int choix;

  if (scanf("%d", &choix) != 1) {
    if (feof(stdin)) {
      flush_ligne();
      return 0;
    }
    choix = -1;
  }
  flush_ligne();
  return choix;
}
