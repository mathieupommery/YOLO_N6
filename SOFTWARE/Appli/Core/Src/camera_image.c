#include "camera_image.h"
static void red_pair(uint8_t *p,uint32_t x,uint32_t y)
{
  p+=(y*CAMERA_WIDTH+(x&~1U))*2U;
  p[0]=82; p[1]=90; p[2]=82; p[3]=240;
}
void Camera_ImageDrawBoxes(uint8_t *p,const CameraAIResult *r)
{
  for(uint32_t i=0;i<r->count && i<CAMERA_MAX_DETECTIONS;i++) {
    const CameraDetection *b=&r->boxes[i];
    uint32_t x0=b->x,y0=b->y,x1=x0+b->width,y1=y0+b->height;
    if(x0>=CAMERA_WIDTH || y0>=CAMERA_HEIGHT || !b->width || !b->height) continue;
    if(x1>CAMERA_WIDTH) x1=CAMERA_WIDTH;
    if(y1>CAMERA_HEIGHT) y1=CAMERA_HEIGHT;
    /* Keep padding immutable when a model predicts across the letterbox. */
    if(y0<CAMERA_PAD_TOP) y0=CAMERA_PAD_TOP;
    if(y1>CAMERA_PAD_TOP+CAMERA_ACTIVE_HEIGHT) y1=CAMERA_PAD_TOP+CAMERA_ACTIVE_HEIGHT;
    if(y0>=y1) continue;
    /* YUY2 shares chroma between adjacent pixels. Align both edges to
       complete pairs and use a two-pixel border inside the active rows. */
    x0 &= ~1U;
    x1 = (x1-1U) & ~1U;
    --y1;
    for(uint32_t x=x0;x<=x1;x+=2) {
      red_pair(p,x,y0);
      red_pair(p,x,y1);
      if(y1>y0+1U) {
        red_pair(p,x,y0+1U);
        red_pair(p,x,y1-1U);
      }
    }
    for(uint32_t y=y0;y<=y1;y++) {red_pair(p,x0,y);red_pair(p,x1,y);}
  }
}
