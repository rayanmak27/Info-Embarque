//Rayan
#include "datalog.h"
#include <stdio.h>
#include <stdlib.h>


// Fichier du datalogger (modifiable à la compilation : -DDATALOG_FICHIER=...)
#ifndef DATALOG_FICHIER
#define DATALOG_FICHIER "/home/rayan/log.csv"
#endif

// Les 8 premières colonnes gardent l'ordre d'origine : les anciens fichiers
// restent lisibles. Les nouvelles colonnes sont ajoutées à la fin.
#define DATALOG_ENTETE "temps_s,rpm,tilt_x,tilt_y,tilt_z,latitude,longitude," \
                       "temp_ambiante,temp_moteur,vitesse_gps_kmh,altitude_m," \
                       "accel_x,accel_y,accel_z\n"

void datalog_write(const DonneesVehicule m)
{
    FILE *fptr;
    fptr = fopen(DATALOG_FICHIER, "a");
    if (fptr == NULL)
    {
        // Avant : fprintf(NULL) faisait planter tout le programme
        perror("[DATALOG] ERREUR ouverture " DATALOG_FICHIER);
        return;
    }

    // Fichier vide : on écrit d'abord le nom des colonnes
    fseek(fptr, 0, SEEK_END);
    if (ftell(fptr) == 0)
        fputs(DATALOG_ENTETE, fptr);

    fprintf(fptr, "%.3f,%.1f,%.2f,%.2f,%.2f,%.6f,%.6f,%.2f,%.2f,%.1f,%.1f,%.3f,%.3f,%.3f\n",
            m.timestamp, m.rpm,
            m.tilt_x, m.tilt_y, m.tilt_z,
            m.latitude, m.longitude,
            m.temp_ambiante, m.temp_moteur,
            m.vitesse_gps, m.altitude,
            m.accel_x, m.accel_y, m.accel_z);
    fclose(fptr);

}

void transfer_log(const char win_or_linux)
{
    //fonction qui envoie d'un linux sur soit un windows soit un linux
    if (win_or_linux == 'l')
    {
        system("scp -o BatchMode=yes '/home/rayan/log.csv' 'rayanmak@172.20.10.11:/home/rayanmak/Documents/Ingé/'");
    }
    else if (win_or_linux == 'w')
    {
        system("scp -o BatchMode=yes '/home/rayan/log.csv' 'matthias delcroix@172.20.10.4:C:/Users/Matthias Delcroix/Desktop/'");
    }
}

