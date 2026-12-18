#ifndef CAMERA_MODEL_ST_H
#define CAMERA_MODEL_ST_H
#include <stdint.h>
#include "camera_config.h"
typedef struct {
  uint16_t x, y, width, height; /* Pixels in the 320x320 letterboxed image. */
  float score;
  uint16_t class_id;
} CameraDetection;
typedef struct {
  uint32_t count;
  CameraDetection boxes[CAMERA_MAX_DETECTIONS];
} CameraAIResult;
typedef enum { CAMERA_AI_OK=0, CAMERA_AI_BUSY=1,
  CAMERA_AI_NOT_AVAILABLE=-1, CAMERA_AI_ERROR=-2 } CameraAIStatus;
/* Adapter contract: RGB interleaved uint8, immutable until Poll completes.
 * Backend must handle quantization/channel layout and output decoding/NMS.
 * Begin/Poll must return promptly; inference must not block USB servicing.
 */
uint8_t *Camera_Model_ST_Input(void);
CameraAIStatus Camera_Model_ST_Init(void);
CameraAIStatus Camera_Model_ST_Begin(const uint8_t *rgb);
CameraAIStatus Camera_Model_ST_Poll(CameraAIResult *result);
#endif
