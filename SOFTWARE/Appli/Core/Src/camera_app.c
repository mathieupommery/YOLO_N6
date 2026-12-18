#include "camera_app.h"
#include "../../../boot_led.h"
#if CAMERA_USE_IMX219
#include "imx219_i2c.h"
#define Sensor_Init IMX219_I2C_Init
#define Sensor_Start IMX219_I2C_Start
#else
#include "ov5647_i2c.h"
#define Sensor_Init OV5647_I2C_Init
#define Sensor_Start OV5647_I2C_Start
#endif
#include "camera_csi.h"
#include "camera_dma.h"
#include "camera_dcmipp.h"
#include "camera_usb.h"
#include "camera_yolo.h"
#include "camera_gpu.h"

WebcamDiagnostics webcam_diag;
CameraDiagnostics camera_diag;
volatile uint32_t webcam_usbx_init_status = 0xffffffffU;

/* DWT profiling only: no peripheral configuration or transfer changes.
 * Record calls are all in the foreground USBX standalone loop.
 * Unsigned subtraction tolerates one CYCCNT wrap (5.37 s at 800 MHz).
 */
static struct { uint64_t total; uint32_t count, max; } timing[CAMERA_TIME_COUNT];
void Camera_TimingRecord(unsigned kind, uint32_t cycles)
{
  if (!webcam_diag.timing_enabled || kind >= CAMERA_TIME_COUNT) return;
  timing[kind].total += cycles;
  timing[kind].count++;
  if (cycles > timing[kind].max) timing[kind].max = cycles;
}
static void timing_publish(void)
{
  volatile CameraTimingSample *dst[CAMERA_TIME_COUNT] = {
    &webcam_diag.usbx_task, &webcam_diag.csi_task, &webcam_diag.usb_task,
    &webcam_diag.payload_copy, &webcam_diag.payload_done_gap
  };
  uint32_t cycles_per_us = SystemCoreClock / 1000000U;
  webcam_diag.timing_cpu_hz = SystemCoreClock;
  if (!cycles_per_us) return;
  for (unsigned i = 0; i < CAMERA_TIME_COUNT; ++i) {
    dst[i]->samples = timing[i].count;
    dst[i]->avg_us = timing[i].count ?
      (uint32_t)(timing[i].total / timing[i].count / cycles_per_us) : 0U;
    dst[i]->max_us = timing[i].max / cycles_per_us;
    timing[i].total = 0; timing[i].count = 0; timing[i].max = 0;
  }
}

CameraPipelineDiagnostics pipeline_diag;
volatile uint32_t camera_usb_enabled=CAMERA_ENABLE_USB;
volatile uint32_t camera_preview_only=0;
static volatile uint32_t usb_irq_sequence;
void App_UsbIRQ(void) { ++usb_irq_sequence; }
#if CAMERA_ENABLE_USB
static int usb_owned, capture_slot=-1, inference_slot=-1;
static uint32_t usb_serviced, usb_tick;
static int usb_kick=1;

static void schedule_display(void)
{
  if(capture_slot>=0 || !camera_usb_enabled || !webcam_diag.streaming) return;
  uint8_t *display=NULL;
  capture_slot=Camera_GPU_ReserveCapture(&display);
  if(capture_slot>=0) Camera_CSI_RequestDisplay(display);
}
#endif
extern DCMIPP_HandleTypeDef hdcmipp;
static int start_sensor(void);
int Camera_AppStart(void)
{
  /* Only DMA bounds-critical checks: CubeMX must configure both packers. */
  if((hdcmipp.Instance->P2PPM0PR & DCMIPP_P2PPM0PR_PITCH)!=CAMERA_RGB_PITCH ||
     (hdcmipp.Instance->P2PPCR & DCMIPP_P2PPCR_FORMAT)!=DCMIPP_PIXEL_PACKER_FORMAT_RGB888_YUV444_1) {
    webcam_diag.error=20;pipeline_diag.state=AI_APP_ERROR;return -1;
  }
#if CAMERA_ENABLE_USB
  if((hdcmipp.Instance->P1PPM0PR & DCMIPP_P1PPM0PR_PITCH)!=CAMERA_YUY2_PITCH ||
     (hdcmipp.Instance->P1PPCR & DCMIPP_P1PPCR_FORMAT)!=DCMIPP_PIXEL_PACKER_FORMAT_YUV422_1) {
    webcam_diag.error=20;pipeline_diag.state=AI_APP_ERROR;return -1;
  }
#endif
  SCB_DisableDCache();SCB_EnableICache();Camera_CSI_Init();
#if CAMERA_ENABLE_USB
  if(webcam_usbx_init_status!=UX_SUCCESS) {webcam_diag.error=10;return -1;}
  if(Camera_GPU_Init()) {webcam_diag.error=22;return -1;}
#endif
  if(Camera_DMA_Init()) {webcam_diag.error=25;return -1;}
  pipeline_diag.model_status=Camera_YOLO_Init();
  if(pipeline_diag.model_status!=CAMERA_AI_OK) {webcam_diag.error=23;return -1;}
  /* Finish the SPI copy and initial sensor delays before attaching to the PC.
     An absent sensor still permits enumeration and a later I2C retry. */
  if (start_sensor()<0) return -1;
#if CAMERA_ENABLE_USB
  if (Camera_USB_Start()) {webcam_diag.error=10; return -1;}
#endif
  return 0;
}

/* Probe only the sensor on retry. Never reinitialize USBX or the NPU. */
static int start_sensor(void)
{
  webcam_diag.i2c_error=0;
  webcam_diag.error=0;
  if (Sensor_Init()) {
    if (webcam_diag.error == 2 && webcam_diag.i2c_error == HAL_I2C_ERROR_AF) {
      webcam_diag.error=0;
      return 1; /* No ACK on the initial ID read. */
    }
    return -1;
  }
  if (Camera_DCMIPP_Init()) return -1;
  /* Arm before enabling sensor streaming. */
  if(Camera_CSI_Start() || Sensor_Start()) return -1;

  pipeline_diag.state=AI_APP_WAIT_CAPTURE;
  CoreDebug->DEMCR|=CoreDebug_DEMCR_TRCENA_Msk;DWT->CTRL|=DWT_CTRL_CYCCNTENA_Msk;
  webcam_diag.timing_enabled=(DWT->CTRL&DWT_CTRL_CYCCNTENA_Msk)!=0;
  webcam_diag.stage=5;return 0;
}
static void finish_frame(void)
{
  Camera_YOLO_Release();pipeline_diag.frames_processed++;
  pipeline_diag.state=AI_APP_WAIT_CAPTURE;
}
/* Green at 1 Hz while waiting, solid after a completed UVC frame.
 * A stalled stream must not leave the LED green indefinitely. */
static void status_led(uint32_t now)
{
  static uint32_t last_frame, last_tick, active, previous=2;
  if (pipeline_diag.state==AI_APP_ERROR || pipeline_diag.state==AI_APP_MODEL_MISSING ||
      webcam_diag.error || webcam_diag.usb_errors) Error_Handler();
  if (!webcam_diag.streaming || webcam_diag.stage!=5) {
    active=0;
    last_frame=webcam_diag.frames_completed;
  } else if (webcam_diag.frames_completed != last_frame) {
    last_frame=webcam_diag.frames_completed;
    active=2;
    last_tick=now;
  } else if (!active) {
    active=1;
    last_tick=now;
  } else if (now-last_tick>2500U) {
    webcam_diag.error=24;
    Error_Handler();
  }
  uint32_t green = active==2 || (now%1000U)<500U;
  if (previous!=green) {
    Led_Set(0,green,0);
    previous=green;
  }
}

void Camera_AppTask(void)
{
  static uint32_t last_tick,last_csi,last_capture,last_usb,last_yolo;
  uint32_t cpu_start;
  uint32_t start=DWT->CYCCNT;
#if CAMERA_ENABLE_USB
  /* OTG completions drive USBX. Keep a tick for control timeouts and
   * deadlines. One pass retires the transfer, the next arms its successor. */
  uint32_t irq=usb_irq_sequence, now_usb=HAL_GetTick();
  int service_usb=usb_kick || irq!=usb_serviced || now_usb!=usb_tick ||
                  !main_profile.sleep_enabled;
  if (service_usb) {
    usb_kick=0; usb_serviced=irq; usb_tick=now_usb;
    cpu_start=Profile_CPUClock();
    ux_system_tasks_run();ux_system_tasks_run();
    Profile_Record(PROFILE_USB,Profile_CPUClock()-cpu_start);
  }
#endif
  Camera_TimingRecord(CAMERA_TIME_USBX,DWT->CYCCNT-start);
  uint32_t tick=HAL_GetTick();
  status_led(tick);
  if (webcam_diag.stage!=5) {
    static uint32_t retry;
    if (!retry) retry=tick+1000U;
    if ((int32_t)(tick-retry)>=0) {
      if (start_sensor()<0) Error_Handler();
      retry=tick+1000U;
    }
    return;
  }
  start=DWT->CYCCNT;Camera_CSI_Task();
  Camera_TimingRecord(CAMERA_TIME_CSI,DWT->CYCCNT-start);
#if CAMERA_ENABLE_USB
  if (service_usb) {
    cpu_start=Profile_CPUClock();
    start=DWT->CYCCNT;Camera_USB_Task();
    Profile_Record(PROFILE_USB,Profile_CPUClock()-cpu_start);
    Camera_TimingRecord(CAMERA_TIME_USB,DWT->CYCCNT-start);
  }
  cpu_start=Profile_CPUClock();
  Camera_GPU_Task();
  Profile_Record(PROFILE_RENDER,Profile_CPUClock()-cpu_start);
  /* USB owns a YUY2 buffer through final EOF completion, not just enqueue. */
  if(usb_owned && !Camera_USB_Busy()) {Camera_GPU_ReleaseUSB();usb_owned=0;}
  if(!camera_usb_enabled || !webcam_diag.streaming) Camera_GPU_DiscardReady();
  else if(!usb_owned && Camera_USB_CanSubmit()) {
    uint32_t sequence;
    const uint8_t *out=Camera_GPU_AcquireUSB(&sequence);
    if(out) {
      if(Camera_USB_Submit(out)) Camera_GPU_ReleaseUSB();
      else {
        usb_owned=1;pipeline_diag.usb_frame_sequence=sequence;
        usb_kick=1; App_Continue();
      }
    }
  }
#endif
  switch(pipeline_diag.state) {
  case AI_APP_WAIT_CAPTURE: {
    if(!camera_preview_only && yolo_diag.model_status==CAMERA_AI_NOT_AVAILABLE) {
      pipeline_diag.state=AI_APP_MODEL_MISSING;break;
    }
    if(Camera_CSI_Failed()) {pipeline_diag.state=AI_APP_ERROR;break;}
    uint32_t sof,sequence;
    const uint8_t *captured=Camera_CSI_AcquireFrame(&sequence,&sof);
    if(!captured) break;
    pipeline_diag.frame_sequence=sequence;
    if(Camera_YOLO_Begin(captured,sequence,camera_preview_only)) {
      pipeline_diag.state=AI_APP_ERROR;
      break;
    }
#if CAMERA_ENABLE_USB
    uint32_t display_sof;
    if(capture_slot>=0 && Camera_CSI_TakeDisplay(&display_sof)) {
      if(display_sof && display_sof==sof) inference_slot=capture_slot;
      else Camera_GPU_CancelCapture(capture_slot);
      capture_slot=-1;
    }
    schedule_display();
#endif
#if CAMERA_USE_IMX219
    /* Read the latest completed ISP statistics at about 10 Hz. */
    static uint32_t last_meter;
    if (sequence-last_meter>=6U) {
      last_meter=sequence;
      uint32_t ae_start=DWT->CYCCNT;
      IMX219_AutoExposure(Camera_DCMIPP_UpdateWhiteBalance());
      Profile_Record(PROFILE_AE,DWT->CYCCNT-ae_start);
    }
#endif
    pipeline_diag.state=AI_APP_YOLO;
    if (camera_preview_only) App_Continue();
    break;
  }
  case AI_APP_YOLO:
    cpu_start=Profile_CPUClock();
    Camera_YOLO_Task();pipeline_diag.model_status=yolo_diag.model_status;
    Profile_Record(PROFILE_YOLO,Profile_CPUClock()-cpu_start);
    if(Camera_YOLO_Dropped()) {
#if CAMERA_ENABLE_USB
      Camera_GPU_CancelCapture(inference_slot);
      inference_slot=-1;
#endif
      Camera_YOLO_Release();
      pipeline_diag.state=AI_APP_WAIT_CAPTURE;
      App_Continue();
      break;
    }
    if(Camera_YOLO_Failed()) {pipeline_diag.state=AI_APP_ERROR;break;}
    if(!Camera_YOLO_Done())break;
    Profile_Result(pipeline_diag.frame_sequence);
    pipeline_diag.detections=Camera_YOLO_Result()->count;
    pipeline_diag.inference_ms=yolo_diag.inference_ms;
#if CAMERA_ENABLE_USB
    if(camera_usb_enabled && webcam_diag.streaming && inference_slot>=0 &&
       Camera_GPU_Begin(inference_slot,Camera_YOLO_Result(),pipeline_diag.frame_sequence)==0)
      inference_slot=-1; /* Renderer owns the YUV and a copy of the boxes. */
    Camera_GPU_CancelCapture(inference_slot); inference_slot=-1;
#endif
    /* Rendering/USB proceed independently; YOLO can immediately run again. */
    finish_frame();
    App_Continue(); /* Render and pick up a capture already available. */
    break;
  case AI_APP_MODEL_MISSING:
    if(camera_preview_only)pipeline_diag.state=AI_APP_WAIT_CAPTURE;
    break;
  default:break;
  }
  uint32_t now=HAL_GetTick(),elapsed=now-last_tick;
  if(elapsed>=1000U) {
    uint32_t csi=camera_diag.eof[0],capture=webcam_diag.frames_captured,usb=webcam_diag.frames_completed;
    webcam_diag.csi_fps=(csi-last_csi)*1000U/elapsed;
    webcam_diag.capture_fps=(capture-last_capture)*1000U/elapsed;
    webcam_diag.usb_fps=(usb-last_usb)*1000U/elapsed;
    uint32_t yolo=yolo_diag.inferences_completed;
    webcam_diag.yolo_fps=((yolo-last_yolo)*1000U+elapsed/2U)/elapsed;
    last_yolo=yolo;
    timing_publish();last_tick=now;last_csi=csi;last_capture=capture;last_usb=usb;
  }
}
