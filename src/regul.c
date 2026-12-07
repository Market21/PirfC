/**
 * @file regul.c
 * @brief Mode REGUL : régulation du poêle sur la température ambiante.
 *
 * Implémentation de la machine à états décrite dans regul.h. Le
 * module ne connaît ni le capteur ni le poêle : le pilote (mode web)
 * lui fournit les mesures et exécute les actions renvoyées.
 */
#include <time.h>

#include "regul.h"

void regul_init(regul_etat_t* etat) {
  etat->poele_on = 0;
  etat->sous_min_depuis = 0;
  etat->sur_max_depuis = 0;
  etat->allume_le = 0;
  etat->verrou_jusqua = 0;
}

int regul_config_valide(const regul_config_t* cfg) {
  return cfg->temp_min < cfg->temp_max && cfg->delai_bas_s > 0 &&
         cfg->delai_haut_s > 0 && cfg->verrou_s >= 0 &&
         cfg->duree_min_s >= 0;
}

/**
 * @brief Allume le poêle : bascule l'état et pose la date d'allumage.
 *
 * @param[in,out] etat        État mis à jour.
 * @param[in]     maintenant  Date de l'allumage.
 */
static void regul_allumer(regul_etat_t* etat, time_t maintenant) {
  etat->poele_on = 1;
  etat->allume_le = maintenant;
  etat->sous_min_depuis = 0;
  etat->sur_max_depuis = 0;
}

/**
 * @brief Éteint le poêle : bascule l'état et pose le verrouillage.
 *
 * @param[in,out] etat        État mis à jour.
 * @param[in]     cfg         Réglages (durée du verrouillage).
 * @param[in]     maintenant  Date de l'extinction.
 */
static void regul_eteindre(regul_etat_t* etat, const regul_config_t* cfg,
                           time_t maintenant) {
  etat->poele_on = 0;
  etat->sur_max_depuis = 0;
  etat->sous_min_depuis = 0;
  etat->verrou_jusqua = maintenant + cfg->verrou_s;
}

regul_action_t regul_evaluer(regul_etat_t* etat, const regul_config_t* cfg,
                             time_t maintenant, int temp) {
  if (etat->poele_on) {
    if (temp > cfg->temp_max) {
      if (etat->sur_max_depuis == 0) {
        etat->sur_max_depuis = maintenant;
      }
      if (maintenant - etat->allume_le >= (time_t)cfg->duree_min_s &&
          maintenant - etat->sur_max_depuis >= (time_t)cfg->delai_haut_s) {
        regul_eteindre(etat, cfg, maintenant);
        return REGUL_ETEINDRE;
      }
    } else {
      etat->sur_max_depuis = 0; /* le seuil haut n'est plus dépassé */
    }
  } else {
    if (temp < cfg->temp_min) {
      if (etat->sous_min_depuis == 0) {
        etat->sous_min_depuis = maintenant;
      }
      if (maintenant >= etat->verrou_jusqua &&
          maintenant - etat->sous_min_depuis >= (time_t)cfg->delai_bas_s) {
        regul_allumer(etat, maintenant);
        return REGUL_ALLUMER;
      }
    } else {
      etat->sous_min_depuis = 0; /* remontée au-dessus du seuil bas */
    }
  }
  return REGUL_RIEN;
}

const char* regul_phase(const regul_etat_t* etat, const regul_config_t* cfg,
                        time_t maintenant) {
  if (etat->poele_on) {
    if (maintenant - etat->allume_le < (time_t)cfg->duree_min_s) {
      return "duree-mini";
    }
    if (etat->sur_max_depuis != 0) {
      return "arret-proche";
    }
    return "en-chauffe";
  }
  if (maintenant < etat->verrou_jusqua) {
    return "verrouillage";
  }
  if (etat->sous_min_depuis != 0) {
    return "attente-bas";
  }
  return "veille";
}
