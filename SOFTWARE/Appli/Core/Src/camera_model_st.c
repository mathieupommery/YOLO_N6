#include "camera_model_st.h"
#include "camera_decode.h"
#include "main.h"
#include "network.h"
#include "ll_aton_rt_user_api.h"
#include "../../../flash_dma.h"

/* LRUN leaves XSPI1 mapped. Prepare-YOLO.ps1 records the raw pool size
 * and checksum in words 3 and 4 of the N6AP header copied by the FSBL. */
#define MODEL_FLASH ((const void *)0x90100000U)
#define MODEL_RAM   ((uint8_t *)0x34350000U)
#define MODEL_BYTES 442576U
_Static_assert(MODEL_BYTES <= 448U * 1024U, "AXISRAM6 overflow");
LL_ATON_DECLARE_NAMED_NN_INSTANCE_AND_INTERFACE(Default)
_Static_assert(LL_ATON_DEFAULT_IN_1_SIZE_BYTES == CAMERA_RGB_BYTES, "RGB input mismatch");
_Static_assert(LL_ATON_DEFAULT_OUT_1_SIZE_BYTES == 16*16*30*sizeof(float), "YOLO output mismatch");

static uint8_t *input;
static const float *output;
static uint32_t started;
volatile uint32_t model_dma_bytes, model_dma_error;

uint8_t *Camera_Model_ST_Input(void) { return input; }

CameraAIStatus Camera_Model_ST_Init(void)
{
  const uint32_t *header = (const uint32_t *)0x34000000U;
  if (header[0] != 0x5041364EU || header[3] != MODEL_BYTES)
    return CAMERA_AI_ERROR;
  model_dma_bytes = model_dma_error = 0;
  if (FlashDMA_Copy(MODEL_RAM, MODEL_FLASH, MODEL_BYTES) != HAL_OK) {
    model_dma_error = HAL_DMA_GetError(&handle_HPDMA1_Channel13);
    return CAMERA_AI_ERROR;
  }
  model_dma_bytes = MODEL_BYTES;
  uint32_t sum = 0;
  for (uint32_t i = 0; i < MODEL_BYTES; ++i) sum += MODEL_RAM[i];
  if (sum != header[4]) return CAMERA_AI_ERROR;
  __DSB();
  LL_ATON_RT_RuntimeInit();
  LL_ATON_RT_Init_Network(&NN_Instance_Default);
  input = LL_Buffer_addr_start(LL_ATON_Input_Buffers_Info(&NN_Instance_Default));
  output = (const float *)LL_Buffer_addr_start(LL_ATON_Output_Buffers_Info(&NN_Instance_Default));
  return CAMERA_AI_OK;
}

CameraAIStatus Camera_Model_ST_Begin(const uint8_t *rgb)
{
  if (rgb != input) return CAMERA_AI_ERROR;
  __DSB();
  started = HAL_GetTick();
  return CAMERA_AI_BUSY;
}

CameraAIStatus Camera_Model_ST_Poll(CameraAIResult *result)
{
  /* Only NO_WFE requires an immediate new pass. NPU0 wakes WFE for
   * asynchronous epochs. Keep servicing USB between consecutive epochs. */
  int rc=LL_ATON_RT_RunEpochBlock(&NN_Instance_Default);
  if (rc==LL_ATON_RT_NO_WFE) App_Continue();
  if (rc!=LL_ATON_RT_DONE)
    return HAL_GetTick()-started > 1000U ? CAMERA_AI_ERROR : CAMERA_AI_BUSY;

  __DSB();
  Camera_DecodePersons(output, result);
  LL_ATON_RT_Reset_Network(&NN_Instance_Default);
  return CAMERA_AI_OK;
}
