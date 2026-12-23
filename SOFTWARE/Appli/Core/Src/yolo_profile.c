#include "yolo_profile.h"
#include "ll_sw.h"

/* GNU ld intercepts calls from network.o without editing generated files.
 * Accumulate 16 completed inferences. Publish only after all fields are set. */
YoloCycles yolo_frame;
static YoloCycles sum;
static uint32_t frames;
volatile struct {
  uint32_t windows, samples, hz;
  YoloCycles total;
} yolo_profile;

void YoloProfile_Start(void)
{
  yolo_frame=(YoloCycles){0};
}

void YoloProfile_Finish(void)
{
  for(unsigned i=0;i<8;i++) sum.conv[i]+=yolo_frame.conv[i];
  for(unsigned i=0;i<2;i++) sum.softmax[i]+=yolo_frame.softmax[i];
#define ADD(field) sum.field+=yolo_frame.field
  ADD(conv_calls); ADD(softmax_calls);
  ADD(cache_before_dma); ADD(cache_input); ADD(cache_output);
  ADD(cache_mcu); ADD(cache_axi);
  ADD(scores); ADD(boxes); ADD(nms); ADD(reset);
  ADD(runtime_cpu); ADD(runtime_wall); ADD(candidates); ADD(detections);
#undef ADD
  if(++frames<16U) return;
  yolo_profile.samples=0;
  yolo_profile.total=sum;
  yolo_profile.hz=SystemCoreClock;
  yolo_profile.windows++;
  yolo_profile.samples=frames;
  frames=0;
  sum=(YoloCycles){0};
}

void __real_ll_sw_forward_conv_integer(Conv_integer_sw_info *info);
void __wrap_ll_sw_forward_conv_integer(Conv_integer_sw_info *info)
{
  unsigned i=yolo_frame.conv_calls++;
  uint32_t t=Profile_CPUClock();
  __real_ll_sw_forward_conv_integer(info);
  if(i<8) yolo_frame.conv[i]=Profile_CPUClock()-t;
}

void __real_ll_sw_forward_softmax_integer(Softmax_integer_sw_info *info);
void __wrap_ll_sw_forward_softmax_integer(Softmax_integer_sw_info *info)
{
  unsigned i=yolo_frame.softmax_calls++;
  uint32_t t=Profile_CPUClock();
  __real_ll_sw_forward_softmax_integer(info);
  if(i<2) yolo_frame.softmax[i]=Profile_CPUClock()-t;
}

#define CACHE_TIMER(fn) \
  void __real_##fn(uint32_t start, uint32_t end); \
  void __wrap_##fn(uint32_t start, uint32_t end) { \
    uint32_t t=Profile_CPUClock(); \
    __real_##fn(start,end); \
    yolo_frame.cache_mcu+=Profile_CPUClock()-t; \
  }
CACHE_TIMER(mcu_cache_clean_range)
CACHE_TIMER(mcu_cache_invalidate_range)
CACHE_TIMER(mcu_cache_clean_invalidate_range)
