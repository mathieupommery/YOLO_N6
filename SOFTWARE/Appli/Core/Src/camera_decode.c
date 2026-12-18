#include "camera_decode.h"
#include <math.h>

/* ST Model Zoo Services, object_detection/tf/src/utils/parse_config.py.
 * Single-class YOLO LC. The class softmax is 1, so only objectness matters. */
static const float anchors[5][2] = {
  {0.076023f,0.258508f}, {0.163031f,0.413531f}, {0.234769f,0.702585f},
  {0.427054f,0.715892f}, {0.748154f,0.857092f}
};
static float sigmoid(float x) { return 1.f/(1.f+expf(-x)); }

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

void Camera_DecodePersons(const float *out, CameraAIResult *result)
{
  /* Keep candidates in descending score order before greedy NMS. */
  static CameraDetection candidates[16*16*5];
  unsigned n=0;
  result->count=0;
  for (unsigned cell=0;cell<256;cell++) {
    for (unsigned a=0;a<5;a++,out+=6) {
      if (!(out[4]>0.f)) continue; /* confidence > 0.5 */
      float cx=CAMERA_AI_VIEW_X+(cell%16+sigmoid(out[0]))*(CAMERA_AI_VIEW_SIZE/16.f);
      float cy=CAMERA_AI_VIEW_Y+(cell/16+sigmoid(out[1]))*(CAMERA_AI_VIEW_SIZE/16.f);
      float dx=anchors[a][0]*expf(out[2])*(CAMERA_AI_VIEW_SIZE/32.f);
      float dy=anchors[a][1]*expf(out[3])*(CAMERA_AI_VIEW_SIZE/32.f);
      float l=fmaxf(CAMERA_AI_VIEW_X,cx-dx), t=fmaxf(CAMERA_PAD_TOP,cy-dy);
      float r=fminf(CAMERA_AI_VIEW_X+CAMERA_AI_VIEW_SIZE,cx+dx), b=fminf(CAMERA_PAD_TOP+CAMERA_ACTIVE_HEIGHT,cy+dy);
      if (!(r>l && b>t)) continue;
      CameraDetection box={(uint16_t)l,(uint16_t)t,(uint16_t)ceilf(r)-(uint16_t)l,
                           (uint16_t)ceilf(b)-(uint16_t)t,sigmoid(out[4]),0};
      unsigned j=n++;
      while (j && candidates[j-1].score<box.score) {
        candidates[j]=candidates[j-1];
        j--;
      }
      candidates[j]=box;
    }
  }
  for (unsigned i=0;i<n && result->count<CAMERA_MAX_DETECTIONS;i++) {
    unsigned j=0;
    while (j<result->count && !overlaps(candidates[i],result->boxes[j])) j++;
    if (j==result->count) result->boxes[result->count++]=candidates[i];
  }
}
