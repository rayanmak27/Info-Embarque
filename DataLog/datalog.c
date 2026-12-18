//Rayan
#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE   /* timegm */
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

/* Les accélérations sont écrites divisées par cette valeur */
#define ACCEL_DIVISEUR 1000.0

static FILE *fichier = NULL;
static char chemin[320] = "";
static char dossier_log[200] = "";
static struct timespec lancement;

/* Horloge GPS : heure UTC reçue + temps écoulé depuis (horloge monotone) */
static int heure_gps_ok = 0;
static time_t gps_epoch;
static struct timespec gps_mono;

static double secondes_depuis(const struct timespec *t0)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (t.tv_sec - t0->tv_sec) + (t.tv_nsec - t0->tv_nsec) / 1e9;
}

static time_t maintenant_gps(void)
{
    return gps_epoch + (time_t)(secondes_depuis(&gps_mono) + 0.5);
}

static void mettre_a_jour_lien(const char *nom)
{
    char lien[220];

    snprintf(lien, sizeof lien, "%s/dernier.csv", dossier_log);
    unlink(lien);
    if (symlink(nom, lien) < 0)
        perror("[DATALOG] lien dernier.csv");
}

/* Renomme le fichier avec l'heure GPS du lancement */
static void renommer_avec_heure_gps(void)
{
    char nom[64], nouveau[320];
    time_t debut = maintenant_gps() - (time_t)(secondes_depuis(&lancement) + 0.5);
    struct tm local;

    localtime_r(&debut, &local);
    strftime(nom, sizeof nom, "log_%Y-%m-%d_%H-%M-%S.csv", &local);
    snprintf(nouveau, sizeof nouveau, "%s/%s", dossier_log, nom);

    if (access(nouveau, F_OK) == 0) {   /* déjà pris : on ajoute un suffixe */
        strftime(nom, sizeof nom, "log_%Y-%m-%d_%H-%M-%S_2.csv", &local);
        snprintf(nouveau, sizeof nouveau, "%s/%s", dossier_log, nom);
    }

    if (rename(chemin, nouveau) == 0) {  /* le fichier reste ouvert */
        printf("[DATALOG] Heure GPS recue : fichier renomme %s\n", nouveau);
        snprintf(chemin, sizeof chemin, "%s", nouveau);
        mettre_a_jour_lien(nom);
    } else {
        perror("[DATALOG] renommage");
    }
}

void datalog_heure_gps(const char *date, const char *heure_utc)
{
    int j, mo, a, h, mi, s;
    struct tm t;

    if (!date || !heure_utc
        || sscanf(date, "%d/%d/%d", &j, &mo, &a) != 3
        || sscanf(heure_utc, "%d:%d:%d", &h, &mi, &s) != 3
        || a < 2024 || a > 2070 || mo < 1 || mo > 12 || j < 1 || j > 31)
        return;                          /* pas encore d'heure valide */

    memset(&t, 0, sizeof t);
    t.tm_year = a - 1900; t.tm_mon = mo - 1; t.tm_mday = j;
    t.tm_hour = h; t.tm_min = mi; t.tm_sec = s;

    gps_epoch = timegm(&t);              /* le GPS donne l'heure UTC */
    clock_gettime(CLOCK_MONOTONIC, &gps_mono);

    if (!heure_gps_ok) {
        heure_gps_ok = 1;
        if (fichier)
            renommer_avec_heure_gps();
    }
}

int datalog_init(void)
{
    char nom[64];
    time_t t = time(NULL);
    struct tm local;

    if (fichier)
        return 0;

    /* Heure belge pour les noms de fichiers et la colonne heure */
    setenv("TZ", DATALOG_FUSEAU, 1);
    tzset();

    if (DATALOG_DOSSIER)
        snprintf(dossier_log, sizeof dossier_log, "%s", (const char *)DATALOG_DOSSIER);
    else
        snprintf(dossier_log, sizeof dossier_log, "%s/logs",
                 getenv("HOME") ? getenv("HOME") : "/tmp");

    if (mkdir(dossier_log, 0775) < 0 && errno != EEXIST) {
        perror("[DATALOG] ERREUR creation du dossier");
        return -1;
    }

    /* Nom provisoire (heure du Pi) tant que le GPS n'a pas donné l'heure */
    if (heure_gps_ok)
        t = maintenant_gps();
    localtime_r(&t, &local);
    strftime(nom, sizeof nom, heure_gps_ok ? "log_%Y-%m-%d_%H-%M-%S.csv"
                                           : "log_attente-gps_%Y-%m-%d_%H-%M-%S.csv",
             &local);
    snprintf(chemin, sizeof chemin, "%s/%s", dossier_log, nom);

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
    mettre_a_jour_lien(nom);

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
    struct tm local;
    char heure[16] = "";   /* vide tant que le GPS n'a pas donné l'heure */

    if (!fichier)
        return;

    clock_gettime(CLOCK_MONOTONIC, &t);
    double depuis_lancement = (t.tv_sec - lancement.tv_sec)
                            + (t.tv_nsec - lancement.tv_nsec) / 1e9;

    if (heure_gps_ok) {
        time_t maintenant = maintenant_gps();
        localtime_r(&maintenant, &local);
        strftime(heure, sizeof heure, "%H:%M:%S", &local);
    }

    fprintf(fichier, "%s,%.1f,%s,%.1f,%.1f,%.2f,%.2f,%.2f,%.6f,%.6f,%.2f,%.2f,%.1f,%.1f,%.6f,%.6f,%.6f\n",
            heure, depuis_lancement,
            (m.etat >= 0 && m.etat <= 2) ? etats[m.etat] : "?",
            m.timestamp, m.rpm,
            m.tilt_x, m.tilt_y, m.tilt_z,
            m.latitude, m.longitude,
            m.temp_ambiante, m.temp_moteur,
            m.vitesse_gps, m.altitude,
            /* accélérations divisées par 1000 (demande de l'équipe) */
            m.accel_x / ACCEL_DIVISEUR, m.accel_y / ACCEL_DIVISEUR,
            m.accel_z / ACCEL_DIVISEUR);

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

