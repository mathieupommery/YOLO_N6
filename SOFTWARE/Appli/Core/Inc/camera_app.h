#ifndef CAMERA_APP_H
#define CAMERA_APP_H
#include "main.h"
#include "camera_config.h"
#include "neural_model_st.h"
/* Shared diagnostics retain their debugger names across the module refactor. */
typedef struct {
  uint32_t samples, avg_us, max_us;
} CameraTimingSample;
enum { CAMERA_TIME_USBX, CAMERA_TIME_CSI, CAMERA_TIME_USB,
       CAMERA_TIME_COPY, CAMERA_TIME_GAP, CAMERA_TIME_COUNT };
void Camera_TimingRecord(unsigned kind, uint32_t cycles);

typedef struct {
  volatile uint32_t stage, error, sensor_id, i2c_error, failed_register;
  volatile uint32_t frames_captured, frames_queued, camera_errors, usb_errors;
  volatile uint32_t dcmipp_error, usb_active, streaming;
  volatile uint32_t usb_speed_mbps, source_first_word, payload_first_word;
  volatile uint32_t packets_completed, bytes_completed, frames_completed;
  volatile uint32_t short_transfers, transfer_status, payload_underflows;
  volatile uint32_t last_frame_bytes;
  volatile uint32_t ram_cr_before, ram_cr_after;
  volatile uint32_t capture_slots_missed;
  volatile uint32_t csi_fps, capture_fps, usb_fps;
  /* Last one-second window; durations include interrupt execution. */
  volatile uint32_t timing_enabled, timing_cpu_hz;
  volatile CameraTimingSample usbx_task, csi_task, usb_task;
  volatile CameraTimingSample payload_copy, payload_done_gap;
  volatile uint32_t yolo_fps, dma_us, dma_error, rgb_dropped;
} WebcamDiagnostics;
extern WebcamDiagnostics webcam_diag;
/* Set to 1 in the debugger to isolate USB from sensor/capture problems. */
typedef struct {
  volatile uint32_t frozen, sensor_read_errors;
  volatile uint32_t sensor_oe0, sensor_oe1, sensor_oe2;
  volatile uint32_t sensor_stream, sensor_mipi, sensor_pad, sensor_frame_off;
  volatile uint32_t csi_clock_hz, dcmipp_clock_hz;
  volatile uint32_t csi_irqs, dcmipp_irqs, sof[4], eof[4];
  volatile uint32_t sr0_seen, sr1_seen, err1_seen, err2_seen;
  volatile uint32_t csi_cr, csi_pcr, csi_pfcr, csi_sr0, csi_sr1;
  volatile uint32_t dcmipp_cmsr1, dcmipp_cmsr2, pipe1_sr, pipe1_fscr, pipe1_fctcr;
  volatile uint32_t pipe1_dst, pipe_state, stop_status;
  volatile uint32_t sensor_pll35, sensor_pll36, sensor_pll37;
  volatile uint32_t sensor_hts, sensor_vts;
  volatile uint32_t sensor_manual, sensor_exposure_lines, sensor_gain_x16;
} CameraDiagnostics;
extern CameraDiagnostics camera_diag;
int Camera_AppStart(void);
void Camera_AppTask(void);
extern volatile uint32_t webcam_usbx_init_status;
typedef enum { AI_APP_WAIT_CAPTURE, AI_APP_YOLO, AI_APP_RENDER,
  AI_APP_MODEL_MISSING, AI_APP_ERROR } CameraAppState;
typedef struct {
  volatile uint32_t state, frames_processed, inference_ms, frame_sequence;
  volatile int32_t model_status;
  volatile uint32_t detections, usb_frame_sequence;
} CameraPipelineDiagnostics;
extern CameraPipelineDiagnostics pipeline_diag;
extern volatile uint32_t camera_usb_enabled;
extern volatile uint32_t camera_preview_only; /* 1: bypass, NOT inference */
#endif
