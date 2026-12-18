#define _GNU_SOURCE

#include <stdio.h>
#include <stdint.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>
#include <fcntl.h>
#include <termios.h>

#include "DataLog/datalog.h"
#include "Ecran/ecran.h"
#include "GPS/gps.h"
#include "Gyro/gyro.h"
#include "Impulsion/impulsion.h"
#include "Temp_Ambiante/tempamb.h"
#include "Temp_Moteur/tempmoteur.h"

static volatile sig_atomic_t actif = 1;

static void arreter(int sig)
{
    (void)sig;
    actif = 0;
}

static double temps(void)
{
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);

    return t.tv_sec + t.tv_nsec / 1e9;
}

static int gps_ouvrir(void)
{
    int fd = open("/dev/ttyAMA5", O_RDONLY | O_NOCTTY | O_NONBLOCK);

    if (fd < 0) return -1;

    struct termios t;

    if (tcgetattr(fd, &t) < 0) {
        close(fd);
        return -1;
    }

    cfmakeraw(&t);

    cfsetispeed(&t, B9600);
    cfsetospeed(&t, B9600);

    t.c_cflag |= CLOCAL | CREAD;

    if (tcsetattr(fd, TCSANOW, &t) < 0) {
        close(fd);
        return -1;
    }

    return fd;
}

int main(void)
{
    signal(SIGINT, arreter);
    signal(SIGTERM, arreter);

    setvbuf(stdout, NULL, _IONBF, 0);

    DonneesVehicule d = {0};
    GpsData gps = {0};

    int mesure = 0;
    int pause = 0;
    int cycle = 0;

    double debut = 0;
    double debut_pause = 0;
    double duree_pause = 0;

    printf("\n=== PROJET INFO EMBARQUEE ===\n");

    int amb_ok = tempamb_init() == 0;
    int mot_ok = tempmoteur_init() == 0;
    int gyro_ok = gyro_init() == 0;
    int imp_ok = impulsion_init() == 0;

    int gps_fd = gps_ouvrir();
    int ecran_ok = ecran_init() == 0;
    int log_ok = datalog_init() == 0;   // fichier CSV créé dès le lancement

    printf("[TEMP AMBIANTE] %s\n", amb_ok ? "OK" : "ERREUR");
    printf("[TEMP MOTEUR]  %s\n", mot_ok ? "OK" : "ERREUR");
    printf("[GYRO]         %s\n", gyro_ok ? "OK" : "ERREUR");
    printf("[IMPULSIONS]   %s\n", imp_ok ? "OK" : "ERREUR");
    printf("[GPS]          %s\n", gps_fd >= 0 ? "OK" : "ERREUR");
    printf("[NEXTION]      %s\n", ecran_ok ? "OK" : "ERREUR");
    printf("[DATALOG]      %s %s\n", log_ok ? "OK" : "ERREUR", datalog_fichier());

    if (gps_fd >= 0)
        gps_init(gps_fd);

    if (ecran_ok)
        ecran_page(PAGE_PRET);

    printf("\n[SYSTEME] Programme démarré\n");

    while (actif) {

        double maintenant = temps();

        // Lecture des boutons
        int evt = ecran_ok ? ecran_read_event() : EVT_AUCUN;

        if (evt == EVT_START) {

            if (!mesure) {

                mesure = 1;
                pause = 0;

                debut = maintenant;
                duree_pause = 0;

                d.timestamp = 0;

                printf("[CHRONO] DEMARRER\n");

                if (ecran_ok)
                    ecran_page(PAGE_MESURE);

            } else if (pause) {

                duree_pause += maintenant - debut_pause;
                pause = 0;

                printf("[CHRONO] CONTINUER\n");

                if (ecran_ok)
                    ecran_page(PAGE_MESURE);
            }
        }

        else if (evt == EVT_PAUSE) {

            if (mesure && !pause) {

                pause = 1;
                debut_pause = maintenant;

                printf("[CHRONO] PAUSE\n");

                if (ecran_ok)
                    ecran_page(PAGE_PAUSE);
            }
        }

        else if (evt == EVT_LOG) {

            // Envoi du fichier log sur le Bureau du PC de Rayan
            printf("[LOG] Bouton log appuye : envoi du fichier au PC\n");
            datalog_envoyer_pc();
        }

        else if (evt == EVT_FIN) {

            if (mesure) {

                mesure = 0;
                pause = 0;

                d.timestamp = 0;

                printf("[CHRONO] FIN\n");

                if (ecran_ok)
                    ecran_page(PAGE_PRET);
            }
        }

        // Chronomètre
        if (mesure) {

            double reference = pause ? debut_pause : maintenant;

            d.timestamp = reference - debut - duree_pause;
        }

        // Impulsions : lues à chaque tour (100 ms) pour ne pas prendre de retard
        if (imp_ok)
            impulsion_lire_rpm(&d.rpm);

        // GPS : lu à chaque tour (100 ms) pour que l'heure GPS soit précise.
        // On vide date/heure avant : elles ne sont remplies que si une trame
        // de CE tour les contient (sinon une ancienne heure serait reprise).
        if (gps_fd >= 0) {
            gps.heure_utc[0] = '\0';
            gps.date[0] = '\0';

            if (gps_Read(&gps) > 0) {

                if (gps.heure_utc[0] && gps.date[0])
                    datalog_heure_gps(gps.date, gps.heure_utc);

                if (gps.fix) {
                    d.latitude = gps.latitude;
                    d.longitude = gps.longitude;
                    d.altitude = gps.altitude_m;
                    d.vitesse_gps = gps.vitesse_kmh;
                }
            }
        }

        // Capteurs : cycle de 100 ms
        switch (cycle) {

        case 0:
            // Demande au Nextion quelle page est affichée
            if (ecran_ok)
                ecran_text("sendme");

            break;

        case 1:
            if (gyro_ok) {

                gyro_get_accel(
                    &d.accel_x,
                    &d.accel_y,
                    &d.accel_z
                );

                gyro_get_angles(
                    &d.tilt_x,
                    &d.tilt_y,
                    &d.tilt_z
                );
            }
            break;

        case 7:
            if (amb_ok)
                tempamb_read(&d.temp_ambiante);
            break;

        case 8:
            if (mot_ok)
                tempmoteur_read(&d.temp_moteur);
            break;

        case 9:
            if (ecran_ok && ecran_display(&d) < 0)
                printf("[NEXTION] ERREUR envoi des valeurs\n");

            // Une ligne par seconde dès le lancement, chrono lancé ou non
            d.etat = !mesure ? DATALOG_ATTENTE
                   : pause   ? DATALOG_PAUSE
                   :           DATALOG_MESURE;
            if (log_ok)
                datalog_write(d);

            break;
        }

        cycle = (cycle + 1) % 10;

        usleep(100000);
    }

    printf("\n[SYSTEME] Arrêt...\n");

    if (ecran_ok)
        ecran_close();

    if (gps_fd >= 0)
        close(gps_fd);

    impulsion_close();

    datalog_close();

    tempamb_close();
    tempmoteur_close();

    printf("[SYSTEME] Programme terminé\n");

    return 0;
}