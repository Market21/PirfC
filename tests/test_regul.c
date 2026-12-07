/**
 * @file test_regul.c
 * @brief Tests unitaires du module regul (mode REGUL).
 *
 * La logique de régulation étant pure (temps et température passés en
 * argument), les scénarios simulent des suites de mesures horodatées
 * et vérifient les actions renvoyées et l'état interne.
 *
 * Compilation (hors build par défaut du projet) :
 *   cmake -DPIRFC_BUILD_TESTS=ON .. && ctest
 *
 * @return 0 si tous les tests passent, 1 sinon.
 */
#include <stdio.h>
#include <string.h>

#include "regul.h"

/* Réglages de référence des tests : seuils 19/21 °C, délais 15 min,
   verrouillage et durée mini 1 h. */
static const regul_config_t CFG_REF = {
    19, 21, 15 * 60, 15 * 60, 60 * 60, 60 * 60};

static int nb_echecs = 0;

/**
 * @brief Vérifie une condition et comptabilise l'échec éventuel.
 *
 * @param[in] texte  Description de la vérification (source).
 * @param[in] ok     Résultat de la vérification.
 * @param[in] ligne  Ligne de l'appel (diagnostics).
 */
static void verifie(const char* texte, int ok, int ligne) {
  if (!ok) {
    printf("ÉCHEC ligne %d : %s\n", ligne, texte);
    nb_echecs++;
  }
}

#define VERIFIER(cond) verifie(#cond, (cond) != 0, __LINE__)

/**
 * @brief Allumage : 15 minutes continues sous le seuil bas.
 */
static void test_allumage(void) {
  regul_etat_t e;
  time_t const t0 = 1000000;

  regul_init(&e);
  VERIFIER(e.poele_on == 0);
  VERIFIER(regul_evaluer(&e, &CFG_REF, t0, 15) == REGUL_RIEN);
  VERIFIER(e.sous_min_depuis == t0);
  /* 15 min moins une seconde : pas encore. */
  VERIFIER(regul_evaluer(&e, &CFG_REF, t0 + 15 * 60 - 1, 15) ==
           REGUL_RIEN);
  /* À la quatorzième minute, retour au-dessus du seuil bas : le
     compteur repart de zéro. */
  VERIFIER(regul_evaluer(&e, &CFG_REF, t0 + 14 * 60, 19) == REGUL_RIEN);
  VERIFIER(e.sous_min_depuis == 0);
  /* Une mesure à 19 °C exactement n'est pas « sous » le seuil. */
  VERIFIER(regul_evaluer(&e, &CFG_REF, t0 + 15 * 60, 19) == REGUL_RIEN);
  VERIFIER(e.sous_min_depuis == 0);
  /* 15 min continues à 18 °C : allumage. */
  VERIFIER(regul_evaluer(&e, &CFG_REF, t0 + 30 * 60, 18) == REGUL_RIEN);
  VERIFIER(regul_evaluer(&e, &CFG_REF, t0 + 45 * 60, 18) ==
           REGUL_ALLUMER);
  VERIFIER(e.poele_on == 1);
  VERIFIER(e.allume_le == t0 + 45 * 60);
  VERIFIER(e.sous_min_depuis == 0);
}

/**
 * @brief Extinction : ni avant la durée minimale, ni sans 15 minutes
 *        continues au-dessus du seuil haut.
 */
static void test_extinction(void) {
  regul_etat_t e;
  time_t const t0 = 2000000;

  regul_init(&e);
  /* Allumage immédiat (compteur déjà écoulé) puis chauffe. */
  VERIFIER(regul_evaluer(&e, &CFG_REF, t0, 10) == REGUL_RIEN);
  VERIFIER(regul_evaluer(&e, &CFG_REF, t0 + 15 * 60, 10) ==
           REGUL_ALLUMER);
  VERIFIER(e.allume_le == t0 + 15 * 60);

  /* Au-dessus du seuil haut en continu : pas d'extinction avant la
     durée minimale d'une heure. */
  VERIFIER(regul_evaluer(&e, &CFG_REF, t0 + 30 * 60, 25) == REGUL_RIEN);
  VERIFIER(e.sur_max_depuis == t0 + 30 * 60);
  VERIFIER(regul_evaluer(&e, &CFG_REF, t0 + 45 * 60, 25) == REGUL_RIEN);
  /* À une heure pile : durée mini écoulée et 30 min au-dessus du
     seuil haut : extinction. */
  VERIFIER(regul_evaluer(&e, &CFG_REF, t0 + 75 * 60, 25) ==
           REGUL_ETEINDRE);
  VERIFIER(e.poele_on == 0);
  VERIFIER(e.verrou_jusqua == t0 + 75 * 60 + 60 * 60);
}

/**
 * @brief Durée chaude interrompue : le compteur ne compte que les
 *        périodes continues au-dessus du seuil haut.
 */
static void test_surchauffe_interrompue(void) {
  regul_etat_t e;
  time_t const t0 = 3000000;

  regul_init(&e);
  VERIFIER(regul_evaluer(&e, &CFG_REF, t0, 10) == REGUL_RIEN);
  VERIFIER(regul_evaluer(&e, &CFG_REF, t0 + 15 * 60, 10) ==
           REGUL_ALLUMER);

  /* 10 min au-dessus du seuil haut, puis redescend : compteur remis
     à zéro, aucune extinction même après la durée mini. */
  VERIFIER(regul_evaluer(&e, &CFG_REF, t0 + 20 * 60, 25) == REGUL_RIEN);
  VERIFIER(regul_evaluer(&e, &CFG_REF, t0 + 30 * 60, 25) == REGUL_RIEN);
  VERIFIER(regul_evaluer(&e, &CFG_REF, t0 + 31 * 60, 20) == REGUL_RIEN);
  VERIFIER(e.sur_max_depuis == 0);
  /* À 21 °C exactement, on n'est pas « au-dessus » du seuil haut. */
  VERIFIER(regul_evaluer(&e, &CFG_REF, t0 + 45 * 60, 21) == REGUL_RIEN);
  VERIFIER(e.sur_max_depuis == 0);
  VERIFIER(regul_evaluer(&e, &CFG_REF, t0 + 90 * 60, 20) == REGUL_RIEN);
  VERIFIER(e.poele_on == 1);

  /* 15 min continues au-dessus du seuil haut, durée mini écoulée :
     extinction. */
  VERIFIER(regul_evaluer(&e, &CFG_REF, t0 + 91 * 60, 25) == REGUL_RIEN);
  VERIFIER(regul_evaluer(&e, &CFG_REF, t0 + 106 * 60, 25) ==
           REGUL_ETEINDRE);
}

/**
 * @brief Verrouillage : pas de rallumage dans l'heure qui suit une
 *        extinction, même si le seuil bas est franchi.
 */
static void test_verrouillage(void) {
  regul_etat_t e;
  time_t extinction = 0;
  time_t const t0 = 4000000;

  regul_init(&e);
  VERIFIER(regul_evaluer(&e, &CFG_REF, t0, 10) == REGUL_RIEN);
  VERIFIER(regul_evaluer(&e, &CFG_REF, t0 + 15 * 60, 10) ==
           REGUL_ALLUMER);
  /* Allumé depuis 55 min : 16 min au-dessus du seuil haut suffisent
     (durée mini écoulée et délai haut écoulé). */
  VERIFIER(regul_evaluer(&e, &CFG_REF, t0 + 70 * 60, 25) == REGUL_RIEN);
  VERIFIER(regul_evaluer(&e, &CFG_REF, t0 + 86 * 60, 25) ==
           REGUL_ETEINDRE);
  extinction = t0 + 86 * 60;

  /* Froid continu pendant tout le verrouillage : rien, même quand le
     délai de 15 min est largement écoulé. */
  VERIFIER(regul_evaluer(&e, &CFG_REF, extinction + 20 * 60, 15) ==
           REGUL_RIEN);
  VERIFIER(regul_evaluer(&e, &CFG_REF, extinction + 59 * 60, 15) ==
           REGUL_RIEN);
  /* Levée du verrou : le compteur de durée froide, parti de
     l'extinction, dépasse déjà 15 min : rallumage immédiat. */
  VERIFIER(regul_evaluer(&e, &CFG_REF, extinction + 60 * 60, 15) ==
           REGUL_ALLUMER);
  VERIFIER(e.allume_le == extinction + 60 * 60);
}

/**
 * @brief Après le verrouillage, un simple passage fugitif sous le
 *        seuil bas ne suffit pas : les 15 min doivent être continues.
 */
static void test_reprise_apres_verrou(void) {
  regul_etat_t e;
  time_t extinction = 0;
  time_t const t0 = 5000000;

  regul_init(&e);
  VERIFIER(regul_evaluer(&e, &CFG_REF, t0, 10) == REGUL_RIEN);
  VERIFIER(regul_evaluer(&e, &CFG_REF, t0 + 15 * 60, 10) ==
           REGUL_ALLUMER);
  VERIFIER(regul_evaluer(&e, &CFG_REF, t0 + 70 * 60, 25) == REGUL_RIEN);
  VERIFIER(regul_evaluer(&e, &CFG_REF, t0 + 86 * 60, 25) ==
           REGUL_ETEINDRE);
  extinction = t0 + 86 * 60;

  /* Verrou levé, mais il fait bon : rien à faire. */
  VERIFIER(regul_evaluer(&e, &CFG_REF, extinction + 70 * 60, 20) ==
           REGUL_RIEN);
  /* Le froid arrive : 15 min continues nécessaires. */
  VERIFIER(regul_evaluer(&e, &CFG_REF, extinction + 71 * 60, 15) ==
           REGUL_RIEN);
  VERIFIER(regul_evaluer(&e, &CFG_REF, extinction + 85 * 60 + 59, 15) ==
           REGUL_RIEN);
  VERIFIER(regul_evaluer(&e, &CFG_REF, extinction + 86 * 60, 15) ==
           REGUL_ALLUMER);
}

/**
 * @brief Phases affichées par regul_phase pour chaque situation.
 */
static void test_phase(void) {
  regul_etat_t e;
  time_t const t0 = 6000000;

  regul_init(&e);
  VERIFIER(strcmp(regul_phase(&e, &CFG_REF, t0), "veille") == 0);
  VERIFIER(regul_evaluer(&e, &CFG_REF, t0, 15) == REGUL_RIEN);
  VERIFIER(strcmp(regul_phase(&e, &CFG_REF, t0), "attente-bas") == 0);
  VERIFIER(regul_evaluer(&e, &CFG_REF, t0 + 15 * 60, 15) ==
           REGUL_ALLUMER);
  VERIFIER(strcmp(regul_phase(&e, &CFG_REF, t0 + 30 * 60),
                  "duree-mini") == 0);
  /* Durée mini d'une heure écoulée (allumage à t0 + 15 min). */
  VERIFIER(strcmp(regul_phase(&e, &CFG_REF, t0 + 80 * 60),
                  "en-chauffe") == 0);
  VERIFIER(regul_evaluer(&e, &CFG_REF, t0 + 81 * 60, 25) == REGUL_RIEN);
  VERIFIER(strcmp(regul_phase(&e, &CFG_REF, t0 + 82 * 60),
                  "arret-proche") == 0);
  VERIFIER(regul_evaluer(&e, &CFG_REF, t0 + 96 * 60, 25) ==
           REGUL_ETEINDRE);
  VERIFIER(strcmp(regul_phase(&e, &CFG_REF, t0 + 97 * 60),
                  "verrouillage") == 0);
}

/**
 * @brief Validation des réglages : seuils croisés et délais nuls
 *        refusés.
 */
static void test_config(void) {
  regul_config_t cfg = CFG_REF;

  VERIFIER(regul_config_valide(&cfg) == 1);
  cfg.temp_min = cfg.temp_max;
  VERIFIER(regul_config_valide(&cfg) == 0);
  cfg.temp_min = cfg.temp_max + 1;
  VERIFIER(regul_config_valide(&cfg) == 0);
  cfg = CFG_REF;
  cfg.delai_bas_s = 0;
  VERIFIER(regul_config_valide(&cfg) == 0);
  cfg = CFG_REF;
  cfg.delai_haut_s = 0;
  VERIFIER(regul_config_valide(&cfg) == 0);
  /* Verrouillage et durée mini nuls : autorisés. */
  cfg = CFG_REF;
  cfg.verrou_s = 0;
  cfg.duree_min_s = 0;
  VERIFIER(regul_config_valide(&cfg) == 1);
}

/**
 * @brief Réglages modifiés : allumage et extinction suivent les
 *        nouvelles temporisations.
 */
static void test_reglages_modifies(void) {
  regul_config_t cfg = CFG_REF;
  regul_etat_t e;
  time_t const t0 = 7000000;

  cfg.temp_min = 10;
  cfg.temp_max = 12;
  cfg.delai_bas_s = 5 * 60;
  cfg.delai_haut_s = 5 * 60;
  cfg.verrou_s = 10 * 60;
  cfg.duree_min_s = 30 * 60;

  regul_init(&e);
  /* 18 °C n'est plus sous le seuil bas abaissé à 10 °C. */
  VERIFIER(regul_evaluer(&e, &cfg, t0, 18) == REGUL_RIEN);
  VERIFIER(e.sous_min_depuis == 0);
  VERIFIER(regul_evaluer(&e, &cfg, t0, 5) == REGUL_RIEN);
  VERIFIER(regul_evaluer(&e, &cfg, t0 + 5 * 60, 5) == REGUL_ALLUMER);
  /* Durée mini 30 min, délai haut 5 min. */
  VERIFIER(regul_evaluer(&e, &cfg, t0 + 6 * 60, 14) == REGUL_RIEN);
  VERIFIER(regul_evaluer(&e, &cfg, t0 + 11 * 60, 14) == REGUL_RIEN);
  VERIFIER(regul_evaluer(&e, &cfg, t0 + 35 * 60, 14) == REGUL_ETEINDRE);
  /* Verrouillage réduit à 10 min. */
  VERIFIER(regul_evaluer(&e, &cfg, t0 + 40 * 60, 5) == REGUL_RIEN);
  VERIFIER(regul_evaluer(&e, &cfg, t0 + 45 * 60, 5) == REGUL_ALLUMER);
}

int main(void) {
  test_allumage();
  test_extinction();
  test_surchauffe_interrompue();
  test_verrouillage();
  test_reprise_apres_verrou();
  test_phase();
  test_config();
  test_reglages_modifies();

  if (nb_echecs != 0) {
    printf("regul : %d échec(s).\n", nb_echecs);
    return 1;
  }
  printf("regul : tous les tests passent.\n");
  return 0;
}
