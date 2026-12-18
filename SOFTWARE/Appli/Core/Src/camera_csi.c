#include "camera_csi.h"
#include "camera_dcmipp.h"
#include "camera_app.h"
#include <string.h>

static uint8_t rgb[2][CAMERA_RGB_BYTES] __attribute__((section(".camera_buffers"),aligned(32)));
static volatile uint32_t last_tick, rgb_sof, failed;
static uint32_t consumed;
static int stopped;
#if CAMERA_ENABLE_USB
enum { EMPTY, REQUESTED, WRITING, COMPLETE };
static volatile unsigned display_state;
static volatile uint32_t display_sof;
static uint8_t *display;
#endif

void Camera_CSI_Init(void)
{
#if CAMERA_AI_PAD_TOP > 0
  memset(rgb,CAMERA_PAD_VALUE,sizeof rgb);
#endif
  __DSB();
}

int Camera_CSI_Start(void)
{
  camera_diag.csi_clock_hz=HAL_RCCEx_GetPeriphCLKFreq(RCC_PERIPHCLK_CSI);
  camera_diag.dcmipp_clock_hz=HAL_RCCEx_GetPeriphCLKFreq(RCC_PERIPHCLK_DCMIPP);
  __HAL_DCMIPP_CSI_ENABLE_IT(CSI,DCMIPP_CSI_IT_SOF0|DCMIPP_CSI_IT_EOF0);
  last_tick=HAL_GetTick();
  const unsigned pad=CAMERA_AI_PAD_TOP*CAMERA_RGB_PITCH;
  if(Camera_DCMIPP_StartRGB(rgb[0]+pad,rgb[1]+pad)!=HAL_OK) {
    webcam_diag.error=9;
    return -1;
  }
  return 0;
}

void Camera_CSI_FrameReady(uint32_t pipe)
{
  if(pipe==DCMIPP_PIPE2) {
    last_tick=HAL_GetTick();
    rgb_sof=camera_diag.sof[0];
    __DMB();
    webcam_diag.frames_captured++;
  }
#if CAMERA_ENABLE_USB
  else if(pipe==DCMIPP_PIPE1 && display_state==WRITING) {
    if(display_sof!=camera_diag.sof[0]) display_sof=0;
    __DMB();
    display_state=COMPLETE;
  }
#endif
}

const uint8_t *Camera_CSI_AcquireFrame(uint32_t *sequence, uint32_t *sof)
{
  uint32_t frame=webcam_diag.frames_captured;
  if(frame==consumed) return NULL;
  uint32_t stamp=last_tick, id=rgb_sof;
#if CAMERA_ENABLE_USB
  /* The two DMA writers may signal completion in either order. */
  if(display_state==WRITING && display_sof==id && HAL_GetTick()-stamp<2U) return NULL;
#endif
  __DMB();
  if(frame!=webcam_diag.frames_captured) return NULL;
  webcam_diag.rgb_dropped+=frame-consumed-1U;
  consumed=frame;
  /* Discard old frames instead of starting DMA near a buffer switch. */
  if(HAL_GetTick()-stamp >= (500U/CAMERA_SENSOR_FPS)) {
    webcam_diag.rgb_dropped++;
    return NULL;
  }
  *sequence=frame;
  *sof=id;
  return rgb[(frame-1U)&1U];
}

#if CAMERA_ENABLE_USB
void Camera_CSI_RequestDisplay(uint8_t *buffer)
{
  display=buffer+CAMERA_PAD_TOP*CAMERA_YUY2_PITCH;
  __DMB();
  display_state=REQUESTED;
}
int Camera_CSI_TakeDisplay(uint32_t *sof)
{
  if(display_state!=COMPLETE) return 0;
  __DMB();
  *sof=display_sof;
  display_state=EMPTY;
  return 1;
}
#endif

void Camera_CSI_Blanking(void)
{
#if CAMERA_ENABLE_USB
  if(display_state!=REQUESTED || !webcam_diag.streaming || !camera_usb_enabled) return;
  uint32_t id=camera_diag.sof[0];
  if(id%(CAMERA_SENSOR_FPS/30U)) return;
  if(!(CSI->SR0 & CSI_SR0_VC0STATEF) || (CSI->SR0 & CSI_SR0_SOF0F)) return;
  display_sof=id+1U;
  display_state=WRITING;
  if(Camera_DCMIPP_SnapshotUSB(display)!=HAL_OK) {
    webcam_diag.error=9;
    failed=1;
  }
  if(CSI->SR0 & CSI_SR0_SOF0F) display_sof=0;
#endif
}

void Camera_CSI_CaptureError(void) { failed=1; }
void Camera_CSI_Task(void)
{
  if(!failed && HAL_GetTick()-last_tick>1000U) {
    failed=1;
    webcam_diag.error=7;
    webcam_diag.camera_errors++;
  }
  if(failed && !stopped) {
    stopped=1;
    (void)Camera_DCMIPP_Stop();
  }
}
int Camera_CSI_Failed(void) {return failed!=0;}
void Camera_CSI_TraceIRQ(void)
{
  uint32_t sr=CSI->SR0;
  camera_diag.csi_irqs++; camera_diag.sr0_seen|=sr;
  camera_diag.err1_seen|=CSI->ERR1; camera_diag.err2_seen|=CSI->ERR2;
  for(unsigned vc=0;vc<4;vc++) {
    if(sr&(CSI_SR0_SOF0F<<vc)) camera_diag.sof[vc]++;
    if(sr&(CSI_SR0_EOF0F<<vc)) camera_diag.eof[vc]++;
  }
}
