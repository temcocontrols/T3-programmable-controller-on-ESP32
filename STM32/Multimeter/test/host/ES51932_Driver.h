#ifndef ES51932_DRIVER_H
#define ES51932_DRIVER_H

#include "stm32f10x.h"
#include "stm32f10x_usart.h"

/*
 * The product header declares the meter front-end and includes the USART
 * API. modbus.c does not call the front-end; it does use the USART
 * constants and functions that this include makes visible.
 */

#endif
