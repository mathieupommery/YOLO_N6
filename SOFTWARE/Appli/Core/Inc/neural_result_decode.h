#pragma once
#include "neural_model_st.h"
/* One INT8 tensor [1, 4 + classes, positions], shared scale and zero.
 * Normalized cx,cy,w,h followed by per-class probabilities (no objectness). */
#define DETECTOR_POSITIONS 1344U
#define DETECTOR_CLASSES   80U
#define DETECTOR_OUTPUT_BYTES ((4U + DETECTOR_CLASSES) * DETECTOR_POSITIONS)

void Camera_DecodeDetections(const int8_t *output, float scale, int zero, CameraAIResult *result);
