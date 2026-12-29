#ifndef __STM32F10x_H
#define __STM32F10x_H

/*
 * Host stand-in for the device header pulled in by crc.h and modbus.h.
 * Typedefs and the USART register block match USER/stm32f10x.h. GPIO bit-band
 * addresses are not mapped here; the RS485 driver pin is stubbed in bitmap.h
 * because that write does not change the received frame.
 */

#include <stdint.h>

typedef uint32_t u32;
typedef uint16_t u16;
typedef uint8_t u8;

typedef volatile uint32_t vu32;
typedef volatile uint16_t vu16;
typedef volatile uint8_t vu8;

#define __IO volatile
#define __I volatile const
#define __O volatile

#define XDATA

typedef enum { RESET = 0, SET = !RESET } FlagStatus, ITStatus;
typedef enum { DISABLE = 0, ENABLE = !DISABLE } FunctionalState;
typedef enum { ERROR = 0, SUCCESS = !ERROR } ErrorStatus;

#define assert_param(expr) ((void)0)

typedef struct
{
  __IO uint16_t SR;
  uint16_t RESERVED0;
  __IO uint16_t DR;
  uint16_t RESERVED1;
  __IO uint16_t BRR;
  uint16_t RESERVED2;
  __IO uint16_t CR1;
  uint16_t RESERVED3;
  __IO uint16_t CR2;
  uint16_t RESERVED4;
  __IO uint16_t CR3;
  uint16_t RESERVED5;
  __IO uint16_t GTPR;
  uint16_t RESERVED6;
} USART_TypeDef;

extern USART_TypeDef host_usart1;
#define USART1 (&host_usart1)

static inline void __set_FAULTMASK(uint32_t mask) { (void)mask; }
static inline void NVIC_SystemReset(void) {}

#endif
