#ifndef FLASH_DMA_H
#define FLASH_DMA_H

#include "hpdma.h"

/* Shared by three independent CubeIDE targets. MX_HPDMA1_Init owns CH13.
 * The NOR is mapped read-only during copies. Both addresses are 8-byte aligned. */
static inline HAL_StatusTypeDef FlashDMA_Copy(void *destination, const void *source, uint32_t bytes)
{
  DMA_HandleTypeDef *dma = &handle_HPDMA1_Channel13;
  uint8_t *dst = destination;
  const uint8_t *src = source;
  const uint32_t block = 32768U;
  if (((uintptr_t)dst | (uintptr_t)src) & 7U) return HAL_ERROR;

  /* Do not leave dirty destination lines that could overwrite the DMA result. */
  uint32_t cached = SCB->CCR & SCB_CCR_DC_Msk;
  if (cached) SCB_CleanInvalidateDCache_by_Addr(destination, (int32_t)bytes);
  __DSB();
  while (bytes >= 8U) {
    uint32_t repeats = bytes / block;
    uint32_t length = repeats ? block : (bytes & ~7U);
    if (!repeats) repeats = 1U;
    if (repeats > 8U) repeats = 8U;
    /* BRC counts down. HAL_DMA_Start reloads only the length of one block. */
    MODIFY_REG(dma->Instance->CBR1, DMA_CBR1_BRC, (repeats-1U) << DMA_CBR1_BRC_Pos);
    HAL_StatusTypeDef rc = HAL_DMA_Start(dma, (uint32_t)src, (uint32_t)dst, length);
    if (rc != HAL_OK) return rc;
    rc = HAL_DMA_PollForTransfer(dma, HAL_DMA_FULL_TRANSFER, 100U);
    if (rc != HAL_OK) return rc;
    uint32_t copied = length * repeats;
    src += copied;
    dst += copied;
    bytes -= copied;
  }
  __DSB();
  if (cached) SCB_InvalidateDCache_by_Addr(destination, (int32_t)(dst - (uint8_t *)destination));
  /* An application binary may end with fewer than eight bytes. */
  for (uint32_t i=0; i<bytes; ++i) dst[i] = src[i];
  __DSB();
  return HAL_OK;
}

#endif
