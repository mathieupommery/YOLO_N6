#include "yolo_profile.h"
#include "neural_model_st.h"
#include "neural_result_decode.h"
#include "main.h"
#include "network.h"
#include "ll_aton_rt_user_api.h"
#include "cacheaxi.h"
#include "npu_cache.h"

/* CubeMX owns CACHEAXI. Use its handle for Neural-ART cache maintenance. */
void npu_cache_clean_range(uint32_t start, uint32_t end)
{
  uint32_t t=Profile_CPUClock();
  if (end > start) HAL_CACHEAXI_CleanByAddr(&hcacheaxi,(uint32_t *)start,end-start);
  yolo_frame.cache_axi+=Profile_CPUClock()-t;
}
void npu_cache_clean_invalidate_range(uint32_t start, uint32_t end)
{
  uint32_t t=Profile_CPUClock();
  if (end > start) HAL_CACHEAXI_CleanInvalidByAddr(&hcacheaxi,(uint32_t *)start,end-start);
  yolo_frame.cache_axi+=Profile_CPUClock()-t;
}

LL_ATON_DECLARE_NAMED_NN_INSTANCE_AND_INTERFACE(network)
_Static_assert(LL_ATON_NETWORK_IN_1_SIZE_BYTES == CAMERA_RGB_BYTES, "RGB input mismatch");
_Static_assert(LL_ATON_NETWORK_OUT_NUM == 1 && LL_ATON_NETWORK_OUT_1_SIZE_BYTES == DETECTOR_OUTPUT_BYTES,
               "Check detector output format in neural_result_decode.h");
_Static_assert(LL_ATON_NETWORK_IN_1_ALIGNMENT % __SCB_DCACHE_LINE_SIZE == 0 &&
               LL_ATON_NETWORK_OUT_1_ALIGNMENT % __SCB_DCACHE_LINE_SIZE == 0 &&
               LL_ATON_NETWORK_IN_1_SIZE_BYTES % __SCB_DCACHE_LINE_SIZE == 0 &&
               LL_ATON_NETWORK_OUT_1_SIZE_BYTES % __SCB_DCACHE_LINE_SIZE == 0,
               "YOLO buffers must occupy whole M55 cache lines");

static uint8_t *input;
static const int8_t *output;
static uint32_t started, runtime_start;

uint8_t *Camera_Model_ST_Input(void) { return input; }

CameraAIStatus Camera_Model_ST_Init(void)
{
  /* The FSBL keeps XSPI2 mapped. No weights copy to AXISRAM6. */
  extern const uint8_t __model_start[], __model_end[];
  const uint32_t *header = (const uint32_t *)0x34000000U;
  const uint32_t bytes = (uintptr_t)__model_end - (uintptr_t)__model_start;
  if (header[0] != 0x5041364EU || header[3] != bytes) return CAMERA_AI_ERROR;
  uint32_t sum=0;
  for (uint32_t i=0; i<bytes; ++i) sum+=__model_start[i];
  if (sum != header[4]) return CAMERA_AI_ERROR;
  LL_ATON_RT_RuntimeInit();
  LL_ATON_RT_Init_Network(&NN_Instance_network);
  input = LL_Buffer_addr_start(LL_ATON_Input_Buffers_Info(&NN_Instance_network));
  output = (const int8_t *)LL_Buffer_addr_start(LL_ATON_Output_Buffers_Info(&NN_Instance_network));
  return CAMERA_AI_OK;
}

CameraAIStatus Camera_Model_ST_Begin(const uint8_t *rgb)
{
  if (rgb != input) return CAMERA_AI_ERROR;
  /* Drop any speculative refills after HPDMA completion, outside the IRQ. */
  uint32_t t=Profile_CPUClock();
  SCB_InvalidateDCache_by_Addr(input, LL_ATON_NETWORK_IN_1_SIZE_BYTES);
  yolo_frame.cache_input=Profile_CPUClock()-t;
  started = HAL_GetTick();
  runtime_start=Profile_WallClock();
  return CAMERA_AI_BUSY;
}

CameraAIStatus Camera_Model_ST_Poll(CameraAIResult *result)
{
  /* Only NO_WFE requires an immediate new pass. NPU0 wakes WFE for
   * asynchronous epochs. Keep servicing USB between consecutive epochs. */
  uint32_t t=Profile_CPUClock();
  int rc=LL_ATON_RT_RunEpochBlock(&NN_Instance_network);
  yolo_frame.runtime_cpu+=Profile_CPUClock()-t;
  if (rc==LL_ATON_RT_NO_WFE) App_Continue();
  if (rc!=LL_ATON_RT_DONE)
    return HAL_GetTick()-started > 1000U ? CAMERA_AI_ERROR : CAMERA_AI_BUSY;

  yolo_frame.runtime_wall=Profile_WallClock()-runtime_start;
  t=Profile_CPUClock();
  /* The final hardware epoch has written the scores and boxes to SRAM. */
  SCB_InvalidateDCache_by_Addr((void *)output, LL_ATON_NETWORK_OUT_1_SIZE_BYTES);
  yolo_frame.cache_output=Profile_CPUClock()-t;
  const LL_Buffer_InfoTypeDef *info=LL_ATON_Output_Buffers_Info(&NN_Instance_network);
  Camera_DecodeDetections(output, info->scale[0], info->offset[0], result);
  t=Profile_CPUClock();
  LL_ATON_RT_Reset_Network(&NN_Instance_network);
  yolo_frame.reset=Profile_CPUClock()-t;
  YoloProfile_Finish();
  return CAMERA_AI_OK;
}
