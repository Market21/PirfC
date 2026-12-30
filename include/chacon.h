/**
 * @file chacon.h
 * @brief API d'émission radio pour les prises Chacon (546xx / RSL3660R).
 */
#ifndef PIRFC_CHACON_H
#define PIRFC_CHACON_H

/* ---------------------------------------------------------------- */
/* Prises Chacon ancienne génération : code fixe, 433,92 MHz OOK     */
/* ---------------------------------------------------------------- */

#define CHACON_GROUPES 4 /* groupes A à D des sélecteurs */
#define CHACON_CANAUX  4 /* canaux 1 à 4 des sélecteurs */

/**
 * @brief Émet une commande vers une prise Chacon.
 *
 * Les prises du set Chacon 54655 (RSL3660R-F + télécommande RSL366T)
 * n'ont pas d'apprentissage : leur adresse est fixée par les
 * sélecteurs au dos de la prise — un groupe (A à D) et un canal
 * (1 à 4). La commande correspondante est émise 10 fois d'affilée sur
 * le GPIO de l'émetteur FS1000A, le même que pour le poêle.
 *
 * @param[in] gpio    Numéro BCM du GPIO relié à l'émetteur.
 * @param[in] groupe  Groupe de la prise (1 = A à 4 = D).
 * @param[in] canal   Canal de la prise (1 à 4).
 * @param[in] on      1 pour allumer, 0 pour éteindre.
 * @return 0 en cas de succès, -1 en cas d'erreur (pigpiod injoignable,
 *         paramètres hors bornes, échec de l'onde).
 */
int pirfc_chacon_send(int gpio, int groupe, int canal, int on);

/**
 * @brief Balayage des 16 adresses possibles d'une prise Chacon.
 *
 * Pour chaque combinaison groupe × canal (dans l'ordre A1, A2, ...,
 * D4) et pour chaque durée T candidate, la fonction émet la commande
 * ON puis, 0,8 s plus tard, la commande OFF, en annonçant chaque test
 * numéroté au terminal. La prise branchée clique donc deux fois au
 * test correspondant à ses sélecteurs, ce qui identifie son adresse
 * — elle reste éteinte à la fin du balayage (~1 min et demie).
 * L'utilisateur note la durée T et le numéro du test qui ont fait
 * cliquer sa prise.
 *
 * @param[in] gpio  Numéro BCM du GPIO relié à l'émetteur.
 * @return 0 en cas de succès, -1 en cas d'erreur d'émission.
 */
int pirfc_chacon_scan(int gpio);

#endif /* PIRFC_CHACON_H */
