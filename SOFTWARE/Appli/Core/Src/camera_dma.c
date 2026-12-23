#include "yolo_profile.h"
#include "camera_dma.h"
#include "camera_app.h"
#include "hpdma.h"

/* CubeMX configures CH12. Each request copies one pitch, repeated 256 times. */
static DMA_HandleTypeDef *const dma = &handle_HPDMA1_Channel12;
static volatile RgbDmaState state;
static uint32_t repeat_bits, started_cycles, sequence;
_Static_assert(CAMERA_RGB_PITCH % 64U == 0, "HPDMA burst alignment");

static void complete(DMA_HandleTypeDef *h)
{
  (void)h;
  __DMB();
  webcam_diag.dma_us = (Profile_WallClock() - started_cycles) / (SystemCoreClock / 1000000U);
  /* A new PIPE2 completion means the source can already be reused. */
  state = webcam_diag.frames_captured == sequence ? RGB_DMA_DONE : RGB_DMA_STALE;
}

static void failure(DMA_HandleTypeDef *h)
{
  webcam_diag.dma_error = HAL_DMA_GetError(h);
  webcam_diag.error = 25;
  state = RGB_DMA_ERROR;
}

int Camera_DMA_Init(void)
{
  repeat_bits = dma->Instance->CBR1 & DMA_CBR1_BRC;
  if (repeat_bits != ((CAMERA_AI_HEIGHT - 1U) << DMA_CBR1_BRC_Pos)) return -1;
  if (HAL_DMA_RegisterCallback(dma, HAL_DMA_XFER_CPLT_CB_ID, complete) != HAL_OK ||
      HAL_DMA_RegisterCallback(dma, HAL_DMA_XFER_ERROR_CB_ID, failure) != HAL_OK) return -1;
  state = RGB_DMA_IDLE;
  return 0;
}

int Camera_DMA_Copy(const uint8_t *src, uint8_t *dst, uint32_t frame)
{
  if (state == RGB_DMA_BUSY) return -1;
  sequence = frame;
  /* PIPE2 is non-cacheable. HPDMA overwrites complete cache lines in the
   * NN input, which also held the previous result. Discard old CPU data. */
  YoloProfile_Start();
  uint32_t t=Profile_CPUClock();
  SCB_InvalidateDCache_by_Addr(dst, CAMERA_RGB_BYTES);
  yolo_frame.cache_before_dma=Profile_CPUClock()-t;
  /* BRC counts down in hardware. HAL_DMA_Start_IT reloads only BNDT. */
  MODIFY_REG(dma->Instance->CBR1, DMA_CBR1_BRC, repeat_bits);
  started_cycles = Profile_WallClock();
  state = RGB_DMA_BUSY;
  __DMB();
  if (HAL_DMA_Start_IT(dma, (uint32_t)src, (uint32_t)dst, CAMERA_RGB_PITCH) != HAL_OK) {
    failure(dma);
    return -1;
  }
  return 0;
}

RgbDmaState Camera_DMA_Status(void) { return state; }
