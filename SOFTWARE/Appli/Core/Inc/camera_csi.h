#ifndef CAMERA_CSI_H
#define CAMERA_CSI_H
#include <stdint.h>
void Camera_CSI_Init(void);
int Camera_CSI_Start(void);
void Camera_CSI_Task(void);
int Camera_CSI_Failed(void);
/* Latest completed frame. Copy immediately, do not hold while running YOLO. */
const uint8_t *Camera_CSI_AcquireFrame(uint32_t *sequence, uint32_t *sof);
void Camera_CSI_RequestDisplay(uint8_t *buffer);
int Camera_CSI_TakeDisplay(uint32_t *sof);
void Camera_CSI_TraceIRQ(void);
void Camera_CSI_FrameReady(uint32_t pipe);
void Camera_CSI_Blanking(void);
void Camera_CSI_CaptureError(void);
#endif
