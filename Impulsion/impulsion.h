#ifndef IMPULSION_H
#define IMPULSION_H

// Mesure de la vitesse du moteur (tr/min) par comptage d'impulsions
//
// GPIO27 : entrée du capteur (broche 13), fronts montants
//   - broche libre : pas d'I2C, SPI, UART ni 1-Wire dessus
//   - pas une broche de démarrage (GPIO0 à 8 ont des rappels imposés)
// Signal : 0 / 3,3 V maximum. Jamais 5 V directement : pont diviseur
// ou optocoupleur si le capteur sort du 5 V ou plus.
// Masse du capteur reliée à une masse du Pi (broche 14, à côté).

// Broche du capteur (numéro GPIO, pas numéro de broche physique)
#ifndef IMPULSION_GPIO
#define IMPULSION_GPIO 27
#endif

// Nombre d'impulsions par tour (aimants, dents, fentes...)
#ifndef IMPULSIONS_PAR_TOUR
#define IMPULSIONS_PAR_TOUR 1
#endif

// Résistance de rappel interne :
//   0 = vers la masse (capteur qui sort 0 / 3,3 V)
//   1 = vers 3,3 V (capteur à collecteur ouvert : effet Hall, optocoupleur)
#ifndef IMPULSION_RAPPEL_HAUT
#define IMPULSION_RAPPEL_HAUT 0
#endif

// Anti-rebond en microsecondes. 100 us = 10 000 impulsions/s maximum,
// soit 600 000 tr/min avec 1 impulsion par tour.
#ifndef IMPULSION_ANTI_REBOND_US
#define IMPULSION_ANTI_REBOND_US 100
#endif

// Sans impulsion pendant ce temps, le moteur est considéré à l'arrêt.
// 2 s = 30 tr/min minimum mesurable avec 1 impulsion par tour.
#ifndef IMPULSION_ARRET_MS
#define IMPULSION_ARRET_MS 2000
#endif

int  impulsion_init(void);              // 0 = OK, -1 = erreur
int  impulsion_lire_rpm(float *rpm);    // non bloquant, 0 = OK, -1 = erreur
void impulsion_close(void);

#endif
