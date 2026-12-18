#ifndef CAMERA_DCMIPP_H
#define CAMERA_DCMIPP_H
#include "main.h"
int Camera_DCMIPP_Init(void);
typedef struct {
  uint32_t enabled, red, green, blue;
  uint32_t red_q7, blue_q7; /* Relative to green, 128 = unity. */
  uint32_t updates, errors;
} CameraWhiteBalance;
extern volatile CameraWhiteBalance camera_awb;
uint32_t Camera_DCMIPP_UpdateWhiteBalance(void);
/* Addresses point to the first active row, after the letterbox top margin. */
HAL_StatusTypeDef Camera_DCMIPP_StartRGB(uint8_t *a, uint8_t *b);
HAL_StatusTypeDef Camera_DCMIPP_SnapshotUSB(uint8_t *yuy2);
HAL_StatusTypeDef Camera_DCMIPP_Stop(void);
void Camera_DCMIPP_TraceIRQ(void);
#endif
