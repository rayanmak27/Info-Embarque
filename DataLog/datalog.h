#ifndef DATALOG_H
#define DATALOG_H

// Aucun GPIO : stockage sur carte microSD
//
// Un nouveau fichier CSV est créé à chaque lancement du programme :
//   ~/logs/log_AAAA-MM-JJ_HH-MM-SS.csv   (+ lien ~/logs/dernier.csv)
// La date et l'heure viennent du GPS (heure belge, DATALOG_FUSEAU). Tant
// que le GPS n'a pas donné l'heure, le fichier s'appelle
// log_attente-gps_<heure du Pi>.csv et la colonne heure est vide ; il est
// renommé avec l'heure GPS du lancement dès que le GPS la donne.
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

#ifndef DATALOG_FUSEAU
#define DATALOG_FUSEAU "Europe/Brussels"
#endif

int  datalog_init(void);                  // crée le fichier, 0 = OK, -1 = erreur
// À appeler à chaque trame GPS : date "jj/mm/aaaa", heure UTC "hh:mm:ss"
void datalog_heure_gps(const char *date, const char *heure_utc);
const char *datalog_fichier(void);        // chemin du fichier en cours
void datalog_write(const DonneesVehicule m);
void datalog_close(void);
void transfer_log(const char win_or_linux); //'w' pour Windows, 'l' pour Linux

// Envoie le fichier en cours sur le Bureau du PC Linux de Rayan, en
// arrière-plan (le programme continue de mesurer pendant l'envoi).
// Destination : 1re ligne de ~/logs/destination.txt (ex. rayanmak@192.168.1.20
// ou rayanmak@pc-rayan.local), sinon DATALOG_DEST_LINUX.
// Le Pi doit pouvoir se connecter sans mot de passe (clé SSH installée
// sur le PC avec ssh-copy-id).
#ifndef DATALOG_DEST_LINUX
#define DATALOG_DEST_LINUX "rayanmak@172.20.10.11"
#endif
void datalog_envoyer_pc(void);


#endif