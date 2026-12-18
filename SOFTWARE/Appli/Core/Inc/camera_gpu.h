#ifndef CAMERA_GPU_H
#define CAMERA_GPU_H
#include "camera_model_st.h"
/* Hardware backend not integrated: CPU renderer is explicit, never simulated GPU. */
typedef enum { CAMERA_RENDER_CPU=0, CAMERA_RENDER_GPU2D=1 } CameraRenderBackend;
typedef struct {
  volatile uint32_t backend, frames_rendered, frames_dropped, render_ms;
  volatile int32_t error;
} CameraGpuDiagnostics;
extern CameraGpuDiagnostics gpu_diag;
int Camera_GPU_Init(void);
/* Reserve before capture, hold through inference, then render or cancel.
 * The CSI module knows only the returned address, never this display pool. */
int Camera_GPU_ReserveCapture(uint8_t **buffer);
void Camera_GPU_CancelCapture(int slot);
int Camera_GPU_Begin(int slot,const CameraAIResult *result,uint32_t sequence);
void Camera_GPU_Task(void);
int Camera_GPU_Busy(void);
const uint8_t *Camera_GPU_AcquireUSB(uint32_t *sequence);
void Camera_GPU_ReleaseUSB(void);
void Camera_GPU_DiscardReady(void);
/* Optional hardware adapter: called after CubeMX's MX_GPU2D_Init.
 * It must validate YUY2 destination support or provide a suitable RGB render path.
 * Default hooks return unavailable, not a successful fake render.
 */
int Camera_GPU2D_BackendInit(void);
int Camera_GPU2D_BackendBegin(uint8_t *yuy2,const CameraAIResult *result);
int Camera_GPU2D_BackendPoll(void); /* 1 busy, 0 done, negative error */
#endif
