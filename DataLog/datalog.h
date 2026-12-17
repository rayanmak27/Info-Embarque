#ifndef DATALOG_H
#define DATALOG_H

// Aucun GPIO : stockage sur carte microSD
//
// Un nouveau fichier CSV est créé à chaque lancement du programme :
//   ~/logs/log_AAAA-MM-JJ_HH-MM-SS.csv   (+ lien ~/logs/dernier.csv)
// Une ligne est écrite et envoyée sur la carte à chaque appel (1 par seconde),
// même hors chrono : la colonne « etat » dit si une mesure est en cours.

// Valeurs de DonneesVehicule.etat
#define DATALOG_ATTENTE 0
#define DATALOG_MESURE  1
#define DATALOG_PAUSE   2

typedef struct
{
    //date et heure de la prise de mesure depuis le début du "chrono"
    double timestamp;

    float temp_ambiante;
    float temp_moteur;
    float rpm;

    double latitude;
    double longitude;
    float vitesse_gps;
    float altitude;

    float accel_x;
    float accel_y;
    float accel_z;
    float tilt_x;
    float tilt_y;
    float tilt_z;

    int etat;   // DATALOG_ATTENTE, DATALOG_MESURE ou DATALOG_PAUSE

} DonneesVehicule;

int  datalog_init(void);                  // crée le fichier, 0 = OK, -1 = erreur
const char *datalog_fichier(void);        // chemin du fichier en cours
void datalog_write(const DonneesVehicule m);
void datalog_close(void);
void transfer_log(const char win_or_linux); //'w' pour Windows, 'l' pour Linux


#endif