#ifndef __BITMAP_H
#define __BITMAP_H

#include "stm32f10x.h"

/*
 * Product macro PAout(n) writes one GPIO output bit (SYSTEM/bitmap.h).
 * modbus.c uses it only as the RS485 transmitter enable. The assignment does
 * not modify USART_RX_BUF or the register index.
 */
extern volatile unsigned long host_pa8_odr;
#define PAout(n) host_pa8_odr

#endif
