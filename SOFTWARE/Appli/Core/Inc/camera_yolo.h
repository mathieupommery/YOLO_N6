#ifndef CAMERA_YOLO_H
#define CAMERA_YOLO_H
#include "camera_model_st.h"
typedef struct {
  volatile int32_t model_status;
  volatile uint32_t frames_copied, inferences_completed, inference_ms, copy_ms;
} CameraYoloDiagnostics;
extern CameraAIResult yolo_result;
extern CameraYoloDiagnostics yolo_diag;
CameraAIStatus Camera_YOLO_Init(void);
int Camera_YOLO_Begin(const uint8_t *capture, uint32_t sequence, int preview_only);
void Camera_YOLO_Task(void);
int Camera_YOLO_Dropped(void);
int Camera_YOLO_Done(void);
int Camera_YOLO_Failed(void);
const uint8_t *Camera_YOLO_Input(void);
const CameraAIResult *Camera_YOLO_Result(void);
void Camera_YOLO_Release(void);
#endif
