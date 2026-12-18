//Rayan
#define _POSIX_C_SOURCE 200809L
#include "datalog.h"
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

// Dossier des fichiers (par défaut ~/logs, modifiable : -DDATALOG_DOSSIER=...)
#ifndef DATALOG_DOSSIER
#define DATALOG_DOSSIER NULL
#endif

#define DATALOG_ENTETE "heure,temps_s,etat,chrono_s,rpm,tilt_x,tilt_y,tilt_z," \
                       "latitude,longitude,temp_ambiante,temp_moteur," \
                       "vitesse_gps_kmh,altitude_m,accel_x,accel_y,accel_z\n"

static FILE *fichier = NULL;
static char chemin[320] = "";
static struct timespec lancement;

int datalog_init(void)
{
    char dossier[200];
    char lien[220];
    char nom[64];
    time_t t = time(NULL);
    struct tm local;

    if (fichier)
        return 0;

    if (DATALOG_DOSSIER)
        snprintf(dossier, sizeof dossier, "%s", (const char *)DATALOG_DOSSIER);
    else
        snprintf(dossier, sizeof dossier, "%s/logs",
                 getenv("HOME") ? getenv("HOME") : "/tmp");

    if (mkdir(dossier, 0775) < 0 && errno != EEXIST) {
        perror("[DATALOG] ERREUR creation du dossier");
        return -1;
    }

    localtime_r(&t, &local);
    strftime(nom, sizeof nom, "log_%Y-%m-%d_%H-%M-%S.csv", &local);
    snprintf(chemin, sizeof chemin, "%s/%s", dossier, nom);

    fichier = fopen(chemin, "w");
    if (!fichier) {
        perror("[DATALOG] ERREUR creation du fichier");
        chemin[0] = '\0';
        return -1;
    }

    fputs(DATALOG_ENTETE, fichier);
    fflush(fichier);
    clock_gettime(CLOCK_MONOTONIC, &lancement);

    // Lien vers le dernier fichier, pratique pour le retrouver
    snprintf(lien, sizeof lien, "%s/dernier.csv", dossier);
    unlink(lien);
    if (symlink(nom, lien) < 0)
        perror("[DATALOG] lien dernier.csv");

    return 0;
}

const char *datalog_fichier(void)
{
    return chemin;
}

void datalog_write(const DonneesVehicule m)
{
    static const char *etats[] = {"attente", "mesure", "pause"};
    struct timespec t;
    time_t maintenant = time(NULL);
    struct tm local;
    char heure[16];

    if (!fichier)
        return;

    clock_gettime(CLOCK_MONOTONIC, &t);
    double depuis_lancement = (t.tv_sec - lancement.tv_sec)
                            + (t.tv_nsec - lancement.tv_nsec) / 1e9;

    localtime_r(&maintenant, &local);
    strftime(heure, sizeof heure, "%H:%M:%S", &local);

    fprintf(fichier, "%s,%.1f,%s,%.1f,%.1f,%.2f,%.2f,%.2f,%.6f,%.6f,%.2f,%.2f,%.1f,%.1f,%.3f,%.3f,%.3f\n",
            heure, depuis_lancement,
            (m.etat >= 0 && m.etat <= 2) ? etats[m.etat] : "?",
            m.timestamp, m.rpm,
            m.tilt_x, m.tilt_y, m.tilt_z,
            m.latitude, m.longitude,
            m.temp_ambiante, m.temp_moteur,
            m.vitesse_gps, m.altitude,
            m.accel_x, m.accel_y, m.accel_z);

    // En direct : la ligne part tout de suite sur la carte SD, et reste
    // enregistrée même si le Pi est débranché brutalement.
    fflush(fichier);
    fsync(fileno(fichier));
}

static volatile int envoi_en_cours = 0;

static void *thread_envoi(void *arg)
{
    (void)arg;
    transfer_log('l');
    envoi_en_cours = 0;
    return NULL;
}

void datalog_envoyer_pc(void)
{
    pthread_t t;

    if (envoi_en_cours) {
        printf("[DATALOG] Envoi deja en cours\n");
        return;
    }
    envoi_en_cours = 1;
    if (pthread_create(&t, NULL, thread_envoi, NULL) != 0) {
        envoi_en_cours = 0;
        printf("[DATALOG] ERREUR lancement de l'envoi\n");
        return;
    }
    pthread_detach(t);
}

void datalog_close(void)
{
    if (fichier) {
        fclose(fichier);
        fichier = NULL;
    }
}

// Destination du PC Linux : ~/logs/destination.txt, sinon DATALOG_DEST_LINUX
static void lire_destination(char *dest, size_t taille)
{
    char fichier_dest[256];
    FILE *f;

    snprintf(dest, taille, "%s", DATALOG_DEST_LINUX);
    snprintf(fichier_dest, sizeof fichier_dest, "%s/logs/destination.txt",
             getenv("HOME") ? getenv("HOME") : "/tmp");

    f = fopen(fichier_dest, "r");
    if (!f)
        return;
    if (fgets(dest, (int)taille, f)) {
        dest[strcspn(dest, " \r\n")] = '\0';
        if (dest[0] == '\0')
            snprintf(dest, taille, "%s", DATALOG_DEST_LINUX);
    }
    fclose(f);
}

void transfer_log(const char win_or_linux)
{
    char cmd[1024];
    char dest[128];

    if (chemin[0] == '\0')
        return;

    //fonction qui envoie d'un linux sur soit un windows soit un linux
    if (win_or_linux == 'l')
    {
        // Le dossier Bureau est demandé au PC (« Bureau » en français,
        // « Desktop » en anglais), Desktop par défaut.
        lire_destination(dest, sizeof dest);
        snprintf(cmd, sizeof cmd,
                 "d=$(ssh -o BatchMode=yes -o ConnectTimeout=5 '%s' "
                 "'xdg-user-dir DESKTOP 2>/dev/null || echo Desktop') && "
                 "scp -o BatchMode=yes -o ConnectTimeout=5 '%s' \"%s:$d/\"",
                 dest, chemin, dest);
        printf("[DATALOG] Envoi de %s vers %s (Bureau)...\n", chemin, dest);
        if (system(cmd) == 0)
            printf("[DATALOG] Envoi OK\n");
        else
            printf("[DATALOG] ERREUR envoi vers %s (PC allume ? meme "
                   "reseau ? cle SSH installee ?)\n", dest);
    }
    else if (win_or_linux == 'w')
    {
        snprintf(cmd, sizeof cmd, "scp -o BatchMode=yes '%s' 'matthias delcroix@172.20.10.4:C:/Users/Matthias Delcroix/Desktop/'", chemin);
        system(cmd);
    }
}

