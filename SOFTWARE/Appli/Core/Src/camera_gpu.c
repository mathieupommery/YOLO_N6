#include "camera_gpu.h"
#include "camera_image.h"
#include "main.h"
CameraGpuDiagnostics gpu_diag;
#if CAMERA_ENABLE_USB
static uint8_t yuy2[2][CAMERA_YUY2_BYTES] __attribute__((section(".camera_buffers"),aligned(32)));
enum { FREE, RESERVED, DRAWING, READY, USB_OWNED };
static unsigned states[2], sequences[2];
static int drawing=-1, transmitting=-1;
static CameraAIResult boxes; /* Own copy: YOLO can immediately reuse its result. */
static uint32_t started;
#endif
__attribute__((weak)) int Camera_GPU2D_BackendInit(void) {return -1;}
__attribute__((weak)) int Camera_GPU2D_BackendBegin(uint8_t *y,const CameraAIResult *b)
{(void)y;(void)b;return -1;}
__attribute__((weak)) int Camera_GPU2D_BackendPoll(void) {return -1;}

int Camera_GPU_Init(void)
{
  gpu_diag.backend=CAMERA_RENDER_BACKEND;
#if CAMERA_ENABLE_USB
  /* Letterbox grey matching RGB(114,114,114), BT.601 limited range.
   * Capture overwrites all active rows before reuse, removing old boxes. */
  for(unsigned i=0;i<2;i++) for(unsigned p=0;p<CAMERA_YUY2_BYTES;p+=4) {
    yuy2[i][p]=114; yuy2[i][p+1]=128;
    yuy2[i][p+2]=114; yuy2[i][p+3]=128;
  }
  if(CAMERA_RENDER_BACKEND==CAMERA_RENDER_GPU2D) return Camera_GPU2D_BackendInit();
#endif
  return 0;
}
int Camera_GPU_ReserveCapture(uint8_t **buffer)
{
  *buffer=NULL;
#if CAMERA_ENABLE_USB
  for(int i=0;i<2;i++) if(states[i]==FREE) {
    states[i]=RESERVED; *buffer=yuy2[i]; return i;
  }
  /* No free buffer yet. Retry after USB EOF without counting a frame loss. */
#endif
  return -1;
}
void Camera_GPU_CancelCapture(int slot)
{
#if CAMERA_ENABLE_USB
  if(slot>=0 && slot<2 && states[slot]==RESERVED) states[slot]=FREE;
#else
  (void)slot;
#endif
}
int Camera_GPU_Begin(int slot,const CameraAIResult *result,uint32_t sequence)
{
#if CAMERA_ENABLE_USB
  if(slot<0 || slot>=2 || states[slot]!=RESERVED || drawing>=0) return -1;
  boxes=*result; sequences[slot]=sequence; started=HAL_GetTick();
  if(CAMERA_RENDER_BACKEND==CAMERA_RENDER_GPU2D) {
    gpu_diag.error=Camera_GPU2D_BackendBegin(yuy2[slot],&boxes);
    if(gpu_diag.error) return -1;
  }
  drawing=slot; states[slot]=DRAWING; return 0;
#else
  (void)slot;(void)result;(void)sequence;return -1;
#endif
}
void Camera_GPU_Task(void)
{
#if CAMERA_ENABLE_USB
  if(drawing<0) return;
  if(CAMERA_RENDER_BACKEND==CAMERA_RENDER_GPU2D) {
    int status=Camera_GPU2D_BackendPoll();
    if(status>0)return;
    if(status<0) {gpu_diag.error=status;states[drawing]=FREE;drawing=-1;return;}
  } else {
    /* YUY2 already produced by PIPE1: only draw detections, no RGB conversion. */
    Camera_ImageDrawBoxes(yuy2[drawing], &boxes);
  }
  /* Keep the newest pending frame. Never recycle the one in flight. */
  Camera_GPU_DiscardReady();
  __DMB();states[drawing]=READY;drawing=-1;
  gpu_diag.render_ms=HAL_GetTick()-started;gpu_diag.frames_rendered++;
#endif
}
int Camera_GPU_Busy(void)
{
#if CAMERA_ENABLE_USB
  return drawing>=0;
#else
  return 0;
#endif
}
const uint8_t *Camera_GPU_AcquireUSB(uint32_t *sequence)
{
#if CAMERA_ENABLE_USB
  if(transmitting>=0)return NULL;
  for(int i=0;i<2;i++) if(states[i]==READY) {
    states[i]=USB_OWNED;transmitting=i;*sequence=sequences[i];return yuy2[i];
  }
#else
  (void)sequence;
#endif
  return NULL;
}
void Camera_GPU_ReleaseUSB(void)
{
#if CAMERA_ENABLE_USB
  if(transmitting>=0) {states[transmitting]=FREE;transmitting=-1;}
#endif
}
void Camera_GPU_DiscardReady(void)
{
#if CAMERA_ENABLE_USB
  for(int i=0;i<2;i++) if(states[i]==READY) {states[i]=FREE;gpu_diag.frames_dropped++;}
#endif
}
