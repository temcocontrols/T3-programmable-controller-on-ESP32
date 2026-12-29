/*
 * Receive, transmit, and interrupt-status operations used by MODBUS/modbus.c.
 * The bodies match STM32F10x_FWLib/src/stm32f10x_usart.c at the lines cited
 * below. USART_ITConfig in that file converts the peripheral pointer to a
 * 32-bit address (the STM32 is a 32-bit core). The same register is selected
 * here with a pointer add so the test can run on a 64-bit host; the bit that
 * is set or cleared is unchanged.
 */

#include "stm32f10x_usart.h"

#define IT_Mask ((uint16_t)0x001F)

/* stm32f10x_usart.c:592-600 */
void USART_SendData(USART_TypeDef* USARTx, uint16_t Data)
{
  USARTx->DR = (Data & (uint16_t)0x01FF);
}

/* stm32f10x_usart.c:609-616 */
uint16_t USART_ReceiveData(USART_TypeDef* USARTx)
{
  return (uint16_t)(USARTx->DR & (uint16_t)0x01FF);
}

/* stm32f10x_usart.c:923-934 */
void USART_ClearFlag(USART_TypeDef* USARTx, uint16_t USART_FLAG)
{
  USARTx->SR = (uint16_t)~USART_FLAG;
}

/*
 * stm32f10x_usart.c:388-431.
 * RXNE is bit 5 of CR1 (USART_IT_RXNE 0x0525). TXE is bit 7 of CR1.
 */
void USART_ITConfig(USART_TypeDef* USARTx, uint16_t USART_IT, FunctionalState NewState)
{
  uint32_t usartreg, itpos, itmask;
  volatile uint16_t *reg;

  usartreg = (((uint8_t)USART_IT) >> 0x05);
  itpos = USART_IT & IT_Mask;
  itmask = (((uint32_t)0x01) << itpos);

  if (usartreg == 0x01)
    reg = &USARTx->CR1;
  else if (usartreg == 0x02)
    reg = &USARTx->CR2;
  else
    reg = &USARTx->CR3;

  if (NewState != DISABLE)
    *reg = (uint16_t)(*reg | (uint16_t)itmask);
  else
    *reg = (uint16_t)(*reg & (uint16_t)~itmask);
}

/* stm32f10x_usart.c:956-1000 */
ITStatus USART_GetITStatus(USART_TypeDef* USARTx, uint16_t USART_IT)
{
  uint32_t itmask = 0x00, usartreg = 0x00;
  ITStatus bitstatus = RESET;

  usartreg = (((uint8_t)USART_IT) >> 0x05);
  itmask = USART_IT & IT_Mask;
  itmask = (uint32_t)0x01 << itmask;

  if (usartreg == 0x01)
    itmask &= USARTx->CR1;
  else if (usartreg == 0x02)
    itmask &= USARTx->CR2;
  else
    itmask &= USARTx->CR3;

  {
    uint32_t bitpos = USART_IT >> 0x08;
    bitpos = (uint32_t)0x01 << bitpos;
    bitpos &= USARTx->SR;
    if ((itmask != (uint16_t)RESET) && (bitpos != (uint16_t)RESET))
      bitstatus = SET;
    else
      bitstatus = RESET;
  }

  return bitstatus;
}
