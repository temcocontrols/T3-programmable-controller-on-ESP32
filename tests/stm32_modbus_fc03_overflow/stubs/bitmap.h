#ifndef __BITMAP_H
#define __BITMAP_H

#include "stm32f10x.h"

/* Host stand-in for the RS485 driver-enable bit. The firmware assigns TXEN. */
extern volatile unsigned long host_pa_out[16];
#define PAout(n) (host_pa_out[(n)])

#endif
