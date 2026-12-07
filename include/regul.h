/**
 * @file regul.h
 * @brief Mode REGUL : régulation du poêle sur la température ambiante.
 *
 * La régulation pilote le poêle en mode manuel : allumage à la
 * puissance REGUL_POWER et à la ventilation REGUL_FAN quand la
 * température reste sous le seuil bas pendant un délai réglable,
 * extinction quand elle reste au-dessus du seuil haut. Deux garde-fous
 * temporisent les bascules :
 *   - après un allumage, le poêle fonctionne au moins duree_min_s,
 *     même si le seuil haut est dépassé entre-temps ;
 *   - après une extinction provoquée par le seuil haut, aucun
 *     rallumage avant verrou_s, même si la température repasse sous
 *     le seuil bas.
 *
 * Le module est volontairement pur : aucune E/S, le temps est passé
 * en argument (time_t), ce qui permet de le tester sans matériel.
 */
#ifndef REGUL_H
#define REGUL_H

#include <time.h>

/**
 * @brief Action demandée par la régulation après une mesure.
 */
typedef enum {
  REGUL_RIEN = 0, /**< Rien à faire : l'état actuel convient. */
  REGUL_ALLUMER,  /**< Allumer le poêle (P1, ventilation 3). */
  REGUL_ETEINDRE  /**< Éteindre le poêle. */
} regul_action_t;

/**
 * @brief Réglages de la régulation, modifiables depuis la page web.
 */
typedef struct {
  int temp_min;     /* °C : allumage après delai_bas_s sous ce seuil */
  int temp_max;     /* °C : extinction après delai_haut_s au-dessus */
  int delai_bas_s;  /* durée continue sous temp_min avant allumage */
  int delai_haut_s; /* durée continue au-dessus de temp_max avant extinction */
  int verrou_s;     /* durée sans rallumage après une extinction */
  int duree_min_s;  /* durée de fonctionnement minimale après allumage */
} regul_config_t;

/**
 * @brief État courant de la régulation (à conserver entre les mesures).
 */
typedef struct {
  int poele_on;            /* 1 = poêle allumé par la régulation */
  time_t sous_min_depuis;  /* début de la période continue sous temp_min,
                              0 si la dernière mesure n'était pas sous le
                              seuil */
  time_t sur_max_depuis;   /* début de la période continue au-dessus de
                              temp_max, 0 sinon */
  time_t allume_le;        /* date de l'allumage (valable si poele_on) */
  time_t verrou_jusqua;    /* date avant laquelle tout rallumage est
                              interdit */
} regul_etat_t;

/**
 * @brief Remet l'état dans sa situation de départ (poêle éteint, aucune
 *        contrainte de verrouillage).
 *
 * @param[out] etat  État à réinitialiser.
 */
void regul_init(regul_etat_t* etat);

/**
 * @brief Vérifie la cohérence des réglages.
 *
 * Le seuil bas doit être strictement inférieur au seuil haut et les
 * délais strictement positifs.
 *
 * @param[in] cfg  Réglages à vérifier.
 * @return 1 si les réglages sont utilisables, 0 sinon.
 */
int regul_config_valide(const regul_config_t* cfg);

/**
 * @brief Intègre une nouvelle mesure et décide de l'action à mener.
 *
 * À appeler pour chaque mesure valide du capteur (typiquement toutes
 * les WEB_SENSOR_PERIOD_S secondes). Les périodes « continue » se
 * construisent entre deux appels : une mesure au-dessus du seuil bas
 * (poêle éteint) ou sous le seuil haut (poêle allumé) remet le
 * compteur correspondant à zéro.
 *
 * Règles appliquées, dans l'ordre :
 *   - poêle éteint, mesure sous temp_min : le compteur de durée froide
 *     tourne ; s'il atteint delai_bas_s et que le verrouillage est
 *     levé, la fonction renvoie REGUL_ALLUMER ;
 *   - poêle allumé, mesure au-dessus de temp_max : le compteur de
 *     durée chaude tourne ; s'il atteint delai_haut_s et que le poêle
 *     a fonctionné au moins duree_min_s, la fonction renvoie
 *     REGUL_ETEINDRE et pose le verrouillage verrou_s.
 *
 * L'état est mis à jour même quand aucune action n'est demandée.
 *
 * @param[in,out] etat        État courant, mis à jour.
 * @param[in]     cfg         Réglages de la régulation.
 * @param[in]     maintenant  Date de la mesure (time()).
 * @param[in]     temp        Température mesurée en degrés Celsius.
 * @return L'action à exécuter (REGUL_RIEN si aucune).
 */
regul_action_t regul_evaluer(regul_etat_t* etat, const regul_config_t* cfg,
                             time_t maintenant, int temp);

/**
 * @brief Phase courante de la régulation, pour l'affichage web.
 *
 * Valeurs possibles : "veille" (poêle éteint, rien en attente),
 * "attente-bas" (durée froide en cours), "verrouillage" (rallumage
 * interdit), "en-chauffe" (poêle allumé), "duree-mini" (poêle allumé,
 * durée minimale non écoulée) et "arret-proche" (poêle allumé, durée
 * chaude en cours).
 *
 * @param[in] etat        État courant.
 * @param[in] cfg          Réglages de la régulation.
 * @param[in] maintenant  Date courante (time()).
 * @return Une chaîne statique décrivant la phase.
 */
const char* regul_phase(const regul_etat_t* etat, const regul_config_t* cfg,
                        time_t maintenant);

#endif /* REGUL_H */
