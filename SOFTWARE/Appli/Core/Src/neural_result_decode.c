#include "yolo_profile.h"
#include "neural_result_decode.h"
#include <math.h>

#if defined(__ARM_FEATURE_MVE) && (__ARM_FEATURE_MVE & 1)
#include <arm_mve.h>
#endif

enum { N = DETECTOR_POSITIONS, CLASSES = DETECTOR_CLASSES, TOP_K = 128 };
_Static_assert(CLASSES > 0 && CLASSES <= 256, "Class index must fit in uint8_t");
#define MIN_SCORE 0.35f

static int overlaps(CameraDetection a, CameraDetection b)
{
  int left = a.x>b.x ? a.x:b.x, top = a.y>b.y ? a.y:b.y;
  int right = a.x+a.width, bottom = a.y+a.height;
  if (right>b.x+b.width) right=b.x+b.width;
  if (bottom>b.y+b.height) bottom=b.y+b.height;
  if (right<=left || bottom<=top) return 0;
  int intersection=(right-left)*(bottom-top);
  return 3*intersection > a.width*a.height+b.width*b.height; /* IoU > 0.5 */
}

/* Scan each plane sequentially. In sparse scenes most groups need only
 * a vector load and threshold comparison. Strict > keeps the first class
 * on ties. The scalar tail also handles builds without Helium. */
static void best_classes(const int8_t *scores, int8_t threshold,
                         int8_t *best, uint8_t *label)
{
  for (unsigned i=0; i<N; ++i) {
    best[i]=scores[i];
    label[i]=0;
  }
  for (unsigned c=1; c<CLASSES; ++c) {
    const int8_t *plane=scores+c*N;
    unsigned i=0;
#if defined(__ARM_FEATURE_MVE) && (__ARM_FEATURE_MVE & 1)
    for (; i+16U<=N; i+=16U) {
      int8x16_t v=vld1q_s8(plane+i);
      if (!vcmpgeq_n_s8(v,threshold)) continue;
      int8x16_t prev=vld1q_s8(best+i);
      mve_pred16_t wins=vcmpgtq_s8(v,prev);
      vst1q_s8(best+i,vmaxq_s8(v,prev));
      vst1q_u8(label+i,vpselq_u8(vdupq_n_u8((uint8_t)c),vld1q_u8(label+i),wins));
    }
#endif
    for (; i<N; ++i) {
      if (plane[i]>=threshold && plane[i]>best[i]) {
        best[i]=plane[i];
        label[i]=(uint8_t)c;
      }
    }
  }
}

void Camera_DecodeDetections(const int8_t *out, float scale, int zero, CameraAIResult *result)
{
  /* Stack is cacheable, unlike the USB-shared .bss. */
  _Alignas(16) int8_t best[N];
  _Alignas(16) uint8_t label[N];
  static CameraDetection candidates[TOP_K];
  uint32_t t0=Profile_CPUClock();
  unsigned n = 0;
  result->count = 0;
  const int threshold = zero + (int)ceilf(MIN_SCORE / scale);
  if (threshold>INT8_MAX) return;
  best_classes(out+4*N,(int8_t)threshold,best,label);
  yolo_frame.scores=Profile_CPUClock()-t0;
  t0=Profile_CPUClock();
  const float unit = CAMERA_AI_VIEW_SIZE * scale;
  for (unsigned i=0; i<N; ++i) {
    if (best[i] < threshold) continue;
    float score = (best[i]-zero)*scale;
    if (n==TOP_K && score<=candidates[n-1].score) continue;
    float cx=CAMERA_AI_VIEW_X+(out[i]-zero)*unit;
    float cy=CAMERA_AI_VIEW_Y+(out[N+i]-zero)*unit;
    float dx=(out[2*N+i]-zero)*unit*0.5f;
    float dy=(out[3*N+i]-zero)*unit*0.5f;
    float l=fmaxf(CAMERA_AI_VIEW_X,cx-dx), t=fmaxf(CAMERA_PAD_TOP,cy-dy);
    float r=fminf(CAMERA_AI_VIEW_X+CAMERA_AI_VIEW_SIZE,cx+dx);
    float b=fminf(CAMERA_PAD_TOP+CAMERA_ACTIVE_HEIGHT,cy+dy);
    if (r-l<2.f || b-t<2.f) continue;
    CameraDetection box={(uint16_t)l,(uint16_t)t,(uint16_t)ceilf(r)-(uint16_t)l,
                         (uint16_t)ceilf(b)-(uint16_t)t,fminf(1.f,score),label[i]};
    unsigned j=n<TOP_K ? n++ : TOP_K-1;
    while (j && candidates[j-1].score<box.score) {
      candidates[j]=candidates[j-1];
      --j;
    }
    candidates[j]=box;
  }
  yolo_frame.boxes=Profile_CPUClock()-t0;
  yolo_frame.candidates=n;
  t0=Profile_CPUClock();
  /* Greedy NMS at IoU 0.5 within each class. */
  for (unsigned i=0; i<n && result->count<CAMERA_MAX_DETECTIONS; ++i) {
    unsigned j=0;
    for (; j<result->count; ++j) {
      if (candidates[i].class_id==result->boxes[j].class_id &&
          overlaps(candidates[i],result->boxes[j])) break;
    }
    if (j==result->count) result->boxes[result->count++]=candidates[i];
  }
  yolo_frame.nms=Profile_CPUClock()-t0;
  yolo_frame.detections=result->count;
}
