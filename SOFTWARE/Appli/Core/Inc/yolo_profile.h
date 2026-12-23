#ifndef YOLO_PROFILE_H
#define YOLO_PROFILE_H
#include "main.h"

/* Foreground only. CPU cycles exclude the IRQs tracked in main.c. */
typedef struct {
  uint32_t conv[8], softmax[2], conv_calls, softmax_calls;
  uint32_t cache_before_dma, cache_input, cache_output, cache_mcu, cache_axi;
  uint32_t scores, boxes, nms, reset;
  uint32_t runtime_cpu, runtime_wall, candidates, detections;
} YoloCycles;

extern YoloCycles yolo_frame;
void YoloProfile_Start(void);
void YoloProfile_Finish(void);
#endif
