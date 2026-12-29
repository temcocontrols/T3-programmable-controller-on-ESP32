#ifndef STM32F10X_H_STUB
#define STM32F10X_H_STUB

#include <stdint.h>

#define __IO volatile
#define __I volatile const
#define __O volatile

typedef uint32_t u32;
typedef uint16_t u16;
typedef uint8_t u8;
typedef __IO uint8_t vu8;
typedef __IO uint16_t vu16;
typedef __IO uint32_t vu32;

#define XDATA

#define SET 1
#define RESET 0
#define ENABLE 1
#define DISABLE 0

#define USART_IT_RXNE 0x0525u
#define USART_IT_TXE 0x0727u
#define USART_FLAG_TC 0x0040u

typedef struct USART_TypeDef {
	volatile uint32_t SR;
	volatile uint32_t DR;
} USART_TypeDef;

extern USART_TypeDef usart1_instance;
#define USART1 (&usart1_instance)

uint16_t USART_ReceiveData(USART_TypeDef *usart);
uint16_t USART_GetITStatus(USART_TypeDef *usart, uint16_t interrupt);
void USART_ITConfig(USART_TypeDef *usart, uint16_t interrupt, uint16_t state);
void USART_SendData(USART_TypeDef *usart, uint16_t data);
void USART_ClearFlag(USART_TypeDef *usart, uint16_t flag);

#define __set_FAULTMASK(x) ((void)(x))
#define NVIC_SystemReset() ((void)0)

#endif
