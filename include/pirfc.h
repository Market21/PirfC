/**
 * @file pirfc.h
 * @brief En-tête principal du projet PirfC
 */
#ifndef PIRFC_H
#define PIRFC_H

#define PIRFC_NAME    "PirfC"
#define PIRFC_VERSION "0.1.0"

/**
 * @brief Lit le modèle de la carte (ex. "Raspberry Pi Model B Rev 2").
 *
 * @param[out] buf   Tampon de sortie.
 * @param[in]  size  Taille du tampon.
 * @return 0 en cas de succès, -1 si le fichier n'existe pas ou erreur de lecture.
 */
int pirfc_get_board_model(char *buf, unsigned size);

#endif /* PIRFC_H */
