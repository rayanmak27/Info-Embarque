#include "raspi.h"

static const char* UART_FOLDER[] = {"/dev/ttyAMA0",
                                    "/dev/ttyS0",
                                    "/dev/ttyAMA10"
                                };


bool Rapsi_IsValid(RASPI raspi)
{
    switch ((uint8_t)raspi) 
    {
        case RASPI_ZERO_1:
        case RASPI_1:
        case RASPI_2:
        case RASPI_ZERO_1W:
        case RASPI_ZERO_2W:
        case RASPI_3:
        case RASPI_4:
        case RASPI_400:
        case RASPI_5:
            return 1;

        default:
            return 0;
    };
}


const char* Raspi_GetUArt_Folder(RASPI raspi)
{
    switch ((uint8_t)raspi) 
    {
        case RASPI_ZERO_1:
        case RASPI_1:
        case RASPI_2:
            return UART_FOLDER[0];

        case RASPI_ZERO_1W:
        case RASPI_ZERO_2W:
        case RASPI_3:
        case RASPI_4:
        case RASPI_400:
            /* /dev/serial0 suit toujours l'UART de GPIO14/15 : ttyAMA0 ou ttyS0
             * selon la config (ttyS0 n'existe pas avec dtoverlay=miniuart-bt). */
            return "/dev/serial0";

        case RASPI_5:
            /* GPIO14/15 = ttyAMA0 (avec dtparam=uart0=on).
             * ttyAMA10 est le petit connecteur de debug, réservé à la console. */
            return UART_FOLDER[0];

        default:
            return "";
    };
}