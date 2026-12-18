// Mesure de la vitesse du moteur en tr/min, fronts montants sur GPIO27
//
// Le noyau horodate chaque front montant (horloge monotone, précision de
// l'ordre de la microseconde) et les garde dans une file : aucune impulsion
// n'est perdue entre deux appels, même si le programme est occupé ailleurs.
//
// impulsion_lire_rpm() vide toute la file et calcule la vitesse moyenne sur
// les impulsions reçues depuis l'appel précédent :
//     tr/min = nb_periodes * 60 s / (IMPULSIONS_PAR_TOUR * duree)
// Appelée toutes les 100 ms, elle donne donc une moyenne sur ~100 ms,
// plus stable qu'une mesure sur une seule période.

#define _POSIX_C_SOURCE 200809L

#include "impulsion.h"

#include <gpiod.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>

#define CHIP "/dev/gpiochip0"
#define TAILLE_FILE 64
#define NS_PAR_MINUTE 60000000000.0

static struct gpiod_chip *chip = NULL;
static struct gpiod_line_request *requete = NULL;
static struct gpiod_edge_event_buffer *file = NULL;

static uint64_t dernier_front_ns = 0;   // 0 = aucune impulsion récente
static float rpm_courant = 0.0f;

static uint64_t maintenant_ns(void)
{
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000ULL + (uint64_t)t.tv_nsec;
}

int impulsion_init(void)
{
    unsigned int gpio = IMPULSION_GPIO;
    struct gpiod_line_settings *reglages = NULL;
    struct gpiod_line_config *config = NULL;
    struct gpiod_request_config *demande = NULL;

    if (requete)
        return 0;

    chip = gpiod_chip_open(CHIP);
    if (!chip)
        goto erreur;

    reglages = gpiod_line_settings_new();
    config = gpiod_line_config_new();
    demande = gpiod_request_config_new();
    file = gpiod_edge_event_buffer_new(TAILLE_FILE);
    if (!reglages || !config || !demande || !file)
        goto erreur;

    gpiod_line_settings_set_direction(reglages, GPIOD_LINE_DIRECTION_INPUT);
    gpiod_line_settings_set_edge_detection(reglages, GPIOD_LINE_EDGE_RISING);
    gpiod_line_settings_set_bias(reglages, IMPULSION_RAPPEL_HAUT
                                 ? GPIOD_LINE_BIAS_PULL_UP
                                 : GPIOD_LINE_BIAS_PULL_DOWN);
    gpiod_line_settings_set_debounce_period_us(reglages,
                                               IMPULSION_ANTI_REBOND_US);
    gpiod_line_settings_set_event_clock(reglages, GPIOD_LINE_CLOCK_MONOTONIC);

    if (gpiod_line_config_add_line_settings(config, &gpio, 1, reglages) < 0)
        goto erreur;

    gpiod_request_config_set_consumer(demande, "impulsions_moteur");
    gpiod_request_config_set_event_buffer_size(demande, 1024);

    requete = gpiod_chip_request_lines(chip, demande, config);
    if (!requete)
        goto erreur;

    gpiod_line_settings_free(reglages);
    gpiod_line_config_free(config);
    gpiod_request_config_free(demande);

    dernier_front_ns = 0;
    rpm_courant = 0.0f;
    return 0;

erreur:
    perror("[IMPULSIONS] init GPIO");
    gpiod_line_settings_free(reglages);
    gpiod_line_config_free(config);
    gpiod_request_config_free(demande);
    impulsion_close();
    return -1;
}

int impulsion_lire_rpm(float *rpm)
{
    uint64_t premier = 0, dernier = 0;
    int nb_fronts = 0;

    if (!requete || !rpm)
        return -1;

    // 1) Vider toute la file des fronts montants (timeout 0 : non bloquant)
    for (;;) {
        int r = gpiod_line_request_wait_edge_events(requete, 0);

        if (r < 0)
            return -1;
        if (r == 0)
            break;

        int n = gpiod_line_request_read_edge_events(requete, file,
                                                    TAILLE_FILE);
        if (n < 0)
            return -1;

        for (int i = 0; i < n; i++) {
            struct gpiod_edge_event *e =
                gpiod_edge_event_buffer_get_event(file, i);
            uint64_t t = gpiod_edge_event_get_timestamp_ns(e);

            if (nb_fronts == 0)
                premier = t;
            dernier = t;
            nb_fronts++;
        }
    }

    // 2) Vitesse moyenne sur les nouvelles impulsions
    if (nb_fronts > 0) {
        // On repart du dernier front de l'appel précédent s'il existe :
        // chaque front ajoute alors une période complète.
        uint64_t debut = dernier_front_ns ? dernier_front_ns : premier;
        int periodes = dernier_front_ns ? nb_fronts : nb_fronts - 1;

        if (periodes > 0 && dernier > debut)
            rpm_courant = (float)(periodes * NS_PAR_MINUTE
                          / ((double)IMPULSIONS_PAR_TOUR * (dernier - debut)));

        dernier_front_ns = dernier;
    }

    // 3) Pas de nouvelle impulsion : le moteur ralentit ou s'arrête
    if (dernier_front_ns) {
        uint64_t ecoule = maintenant_ns() - dernier_front_ns;

        if (ecoule > (uint64_t)IMPULSION_ARRET_MS * 1000000ULL) {
            rpm_courant = 0.0f;
            dernier_front_ns = 0;
        } else if (nb_fronts == 0) {
            // Le tour en cours dure déjà « ecoule » : la vitesse ne peut
            // pas être plus grande que ça. Fait baisser l'affichage
            // progressivement au lieu de rester figé à l'ancienne valeur.
            float plafond = (float)(NS_PAR_MINUTE
                            / ((double)IMPULSIONS_PAR_TOUR * ecoule));
            if (plafond < rpm_courant)
                rpm_courant = plafond;
        }
    }

    *rpm = rpm_courant;
    return 0;
}

void impulsion_close(void)
{
    if (file) {
        gpiod_edge_event_buffer_free(file);
        file = NULL;
    }
    if (requete) {
        gpiod_line_request_release(requete);
        requete = NULL;
    }
    if (chip) {
        gpiod_chip_close(chip);
        chip = NULL;
    }
}
