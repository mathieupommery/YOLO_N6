#ifndef CAMERA_DMA_H
#define CAMERA_DMA_H
#include <stdint.h>
typedef enum { RGB_DMA_IDLE, RGB_DMA_BUSY, RGB_DMA_DONE, RGB_DMA_STALE, RGB_DMA_ERROR } RgbDmaState;
int Camera_DMA_Init(void);
int Camera_DMA_Copy(const uint8_t *src, uint8_t *dst, uint32_t sequence);
RgbDmaState Camera_DMA_Status(void);
#endif
