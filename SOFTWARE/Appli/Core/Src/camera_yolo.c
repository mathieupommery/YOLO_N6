#include "camera_yolo.h"
#include "main.h"
#include "camera_dma.h"
#include "camera_app.h"
static uint8_t *input;
CameraAIResult yolo_result;
static CameraAIResult result;
enum { IDLE, COPYING, BEGIN_INFERENCE, INFERENCE, DONE, DROPPED, FAILED };
static unsigned state;
static uint32_t started;
static uint32_t inference_start;
CameraYoloDiagnostics yolo_diag;
CameraAIStatus Camera_YOLO_Init(void)
{ state=IDLE; yolo_diag.model_status=Camera_Model_ST_Init();
  input=Camera_Model_ST_Input(); return yolo_diag.model_status; }
int Camera_YOLO_Begin(const uint8_t *capture,uint32_t sequence,int preview_only)
{
  if(state!=IDLE || !capture) return -1;
  result.count=0;
  if(preview_only) { state=DONE; return 0; }
  started=HAL_GetTick();
  if(Camera_DMA_Copy(capture,input,sequence)) return -1;
  state=COPYING;
  return 0;
}
void Camera_YOLO_Task(void)
{
  switch(state) {
  case COPYING: {
    RgbDmaState dma=Camera_DMA_Status();
    if(dma==RGB_DMA_DONE) {
      __DMB();
      Profile_Record(PROFILE_DMA,webcam_diag.dma_us*(SystemCoreClock/1000000U));
      yolo_diag.frames_copied++;
      yolo_diag.copy_ms=HAL_GetTick()-started;
      state=BEGIN_INFERENCE;
      App_Continue();
    } else if(dma==RGB_DMA_STALE) {
      webcam_diag.rgb_dropped++;
      state=DROPPED;
    } else if(dma==RGB_DMA_ERROR || HAL_GetTick()-started>100U) {
      webcam_diag.error=25;
      state=FAILED;
    }
    break;
  }
  case BEGIN_INFERENCE:
    inference_start=Profile_WallClock();
    started=HAL_GetTick(); yolo_diag.model_status=Camera_Model_ST_Begin(input);
    state=yolo_diag.model_status<0?FAILED:INFERENCE;
    App_Continue();
    break;
  case INFERENCE:
    yolo_diag.model_status=Camera_Model_ST_Poll(&result);
    if(yolo_diag.model_status==CAMERA_AI_BUSY) break;
    if(yolo_diag.model_status!=CAMERA_AI_OK) {state=FAILED;break;}
    if(result.count>CAMERA_MAX_DETECTIONS) result.count=CAMERA_MAX_DETECTIONS;
    Profile_Record(PROFILE_INFERENCE,Profile_WallClock()-inference_start);
    yolo_diag.inference_ms=HAL_GetTick()-started;
    yolo_result=result; yolo_diag.inferences_completed++; state=DONE; break;
  default: break;
  }
}
int Camera_YOLO_Dropped(void) {return state==DROPPED;}
int Camera_YOLO_Done(void) {return state==DONE;}
int Camera_YOLO_Failed(void) {return state==FAILED;}
const uint8_t *Camera_YOLO_Input(void) {return input;}
const CameraAIResult *Camera_YOLO_Result(void) {return &result;}
void Camera_YOLO_Release(void) {if(state==DONE || state==DROPPED) state=IDLE;}
