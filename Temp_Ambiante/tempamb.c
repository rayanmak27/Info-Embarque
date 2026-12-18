/* tempamb.c - DS18B20 (GPIO17, 1-Wire) via le pilote noyau w1_therm.
 *
 * Fonctionnement non bloquant : chaque appel à tempamb_read()
 *   1) lit le résultat de la conversion lancée à l'appel précédent,
 *   2) lance une nouvelle conversion (écriture "trigger", retour immédiat).
 * Appelé 1 fois par seconde, la conversion (~750 ms) est toujours finie.
 *
 * Codes de retour : 0 = OK, valeur négative = -errno
 *   -EAGAIN : premier appel, aucune conversion encore disponible
 *   -EBUSY  : conversion pas finie (appels trop rapprochés)
 *   -EIO    : valeur invalide / erreur CRC
 *   -ENODEV : sonde absente ; -ENOTSUP : noyau trop ancien (< 4.19)
 * En cas d'erreur, *temperature n'est pas modifié.
 *
 * Sans les droits root, therm_bulk_read n'est pas accessible en écriture.
 * On passe alors en mode « thread » : un thread lit .../28-xxx/temperature
 * (le noyau fait la conversion, ce qui bloque ~750 ms) une fois par seconde
 * et tempamb_read() renvoie la dernière valeur lue, sans jamais bloquer.
 *
 * La ligne DATA a besoin d'une résistance de rappel vers 3,3 V. Sans
 * résistance externe de 4,7 kOhm, la ligne reste à 0 et le pilote lit des
 * zéros : 0,000 °C, CRC valide, donc AUCUNE erreur visible. tempamb_init()
 * active donc toujours la résistance interne du Pi (« pinctrl set 17 pu »,
 * sans root : groupe gpio), qui est perdue à chaque redémarrage.
 * Si la sonde n'est pas encore connue du bus, elle apparaît au prochain
 * balayage (jusqu'à ~10 s) : le thread la cherche en arrière-plan et
 * tempamb_read() renvoie -ENODEV en attendant.
 */
#define _POSIX_C_SOURCE 200809L
#include "tempamb.h"

#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

#define W1_DIR            "/sys/bus/w1/devices/"
#define PATH_LEN          192
#define TEMP_MIN_MC       (-55000)  /* plage du DS18B20, en milli-°C */
#define TEMP_MAX_MC       125000
#define TEMP_POWER_ON_MC  85000     /* valeur de reset = conversion non faite */
#define TEMPAMB_GPIO      "17"      /* broche DATA de la sonde */

static char s_bulk_path[PATH_LEN];  /* .../w1_bus_masterN/therm_bulk_read */
static char s_temp_path[PATH_LEN];  /* .../28-xxxxxxxxxxxx/temperature    */
static int  s_ready   = 0;
static int  s_pending = 0;          /* une conversion a été lancée */

/* Mode thread (programme lancé sans sudo) */
static int             s_mode_thread = 0;
static volatile int    s_stop        = 0;
static pthread_t       s_thread;
static pthread_mutex_t s_verrou      = PTHREAD_MUTEX_INITIALIZER;
static float           s_valeur      = 0.0f;
static int             s_etat        = -EAGAIN; /* 0 = valeur dispo, sinon -errno */

static int find_path(const char *pattern, const char *suffix,
                     char *out, size_t len)
{
    glob_t g;
    if (glob(pattern, 0, NULL, &g) != 0)
        return -ENODEV;
    int n = snprintf(out, len, "%s%s", g.gl_pathv[0], suffix);
    globfree(&g);
    return (n < 0 || (size_t)n >= len) ? -ENAMETOOLONG : 0;
}

static int read_text(const char *path, char *buf, size_t len)
{
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return -errno;
    ssize_t n = read(fd, buf, len - 1);
    int e = errno;
    close(fd);
    if (n < 0)
        return -e;
    buf[n] = '\0';
    return 0;
}

static int trigger(void)
{
    int fd = open(s_bulk_path, O_WRONLY | O_CLOEXEC);
    if (fd < 0)
        return -errno;
    ssize_t n = write(fd, "trigger", 7);
    int e = errno;
    close(fd);
    if (n != 7)
        return (n < 0) ? -e : -EIO;
    return 0;
}

/* Lit .../temperature (bloquant ~750 ms) et vérifie la valeur */
static int lire_temperature(float *temperature)
{
    char buf[32];
    char *end;
    int rc = read_text(s_temp_path, buf, sizeof buf);
    if (rc < 0)
        return rc;
    long mc = strtol(buf, &end, 10);
    if (end == buf || mc < TEMP_MIN_MC || mc > TEMP_MAX_MC
        || mc == TEMP_POWER_ON_MC)
        return -EIO;
    *temperature = (float)mc / 1000.0f;
    return 0;
}

/* Active la résistance de rappel interne de la broche DATA */
static void activer_pullup(void)
{
    if (system("pinctrl set " TEMPAMB_GPIO " pu >/dev/null 2>&1") != 0)
        fprintf(stderr, "[TEMP AMBIANTE] impossible d'activer la resistance "
                        "de rappel (pinctrl)\n");
}

static void *boucle_thread(void *arg)
{
    (void)arg;
    while (!s_stop) {
        float t;
        int rc;

        if (s_temp_path[0] == '\0') {
            /* Sonde pas encore détectée par le bus : on la cherche */
            rc = find_path(W1_DIR "28-*", "/temperature",
                           s_temp_path, sizeof s_temp_path);
            if (rc < 0)
                s_temp_path[0] = '\0';
            else
                printf("[TEMP AMBIANTE] sonde detectee\n");
        }

        rc = (s_temp_path[0] != '\0') ? lire_temperature(&t) : -ENODEV;

        pthread_mutex_lock(&s_verrou);
        if (rc == 0)
            s_valeur = t;
        s_etat = rc;
        pthread_mutex_unlock(&s_verrou);

        struct timespec pause = {1, 0};
        nanosleep(&pause, NULL);
    }
    return NULL;
}

int tempamb_init(void)
{
    int rc;

    s_ready = 0;
    s_pending = 0;

    /* Toujours : sans résistance de rappel, les lectures valent 0 °C sans erreur */
    activer_pullup();

    rc = find_path(W1_DIR "w1_bus_master*", "/therm_bulk_read",
                   s_bulk_path, sizeof s_bulk_path);
    if (rc < 0)
        return rc;
    rc = find_path(W1_DIR "28-*", "/temperature",
                   s_temp_path, sizeof s_temp_path);
    int sonde_absente = (rc < 0);
    if (sonde_absente) {
        /* Le thread attend que le bus trouve la sonde */
        s_temp_path[0] = '\0';
        printf("[TEMP AMBIANTE] sonde pas encore detectee, recherche en cours...\n");
    }
    if (sonde_absente || access(s_bulk_path, W_OK) != 0) {
        /* Thread : pas root, ou sonde à attendre. Ne bloque pas le programme. */
        s_stop = 0;
        s_etat = -EAGAIN;
        if (pthread_create(&s_thread, NULL, boucle_thread, NULL) != 0)
            return -ENOTSUP;
        s_mode_thread = 1;
        s_ready = 1;
        return 0;
    }

    s_ready = 1;
    return trigger() == 0 ? (s_pending = 1, 0) : 0; /* 1re conversion lancée */
}

int tempamb_read(float *temperature)
{
    char buf[32];
    int rc, result;

    if (!s_ready || temperature == NULL)
        return -ENODEV;

    if (s_mode_thread) {
        pthread_mutex_lock(&s_verrou);
        rc = s_etat;
        if (rc == 0)
            *temperature = s_valeur;
        pthread_mutex_unlock(&s_verrou);
        return rc;
    }

    if (!s_pending) {                 /* rien à lire : on (re)lance */
        rc = trigger();
        if (rc == 0)
            s_pending = 1;
        return rc < 0 ? rc : -EAGAIN;
    }

    /* État : "1" en cours, "0" terminée, "-1" erreur */
    rc = read_text(s_bulk_path, buf, sizeof buf);
    if (rc < 0)
        return rc;
    long st = strtol(buf, NULL, 10);
    if (st == 1)
        return -EBUSY;                /* on garde s_pending : on réessaiera */
    if (st != 0) {
        s_pending = 0;
        return -EIO;
    }

    /* Température en milli-°C (CRC déjà vérifié par le pilote) */
    result = 0;
    rc = read_text(s_temp_path, buf, sizeof buf);
    if (rc < 0) {
        result = rc;
    } else {
        char *end;
        long mc = strtol(buf, &end, 10);
        if (end == buf || mc < TEMP_MIN_MC || mc > TEMP_MAX_MC
            || mc == TEMP_POWER_ON_MC)
            result = -EIO;
        else
            *temperature = (float)mc / 1000.0f;
    }

    /* Relance immédiatement la conversion suivante */
    s_pending = (trigger() == 0);
    return result;
}

void tempamb_close(void)
{
    if (s_mode_thread) {
        s_stop = 1;
        pthread_join(s_thread, NULL);
        s_mode_thread = 0;
    }
    s_ready = 0;
    s_pending = 0;
}