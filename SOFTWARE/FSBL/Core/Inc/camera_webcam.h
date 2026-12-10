#ifndef CAMERA_WEBCAM_H
#define CAMERA_WEBCAM_H
#include "main.h"
#define WEBCAM_WIDTH 320U
#define WEBCAM_HEIGHT 240U
#define WEBCAM_FRAME_BYTES (WEBCAM_WIDTH * WEBCAM_HEIGHT * 2U)
#define WEBCAM_HS_FPS 15U
#define WEBCAM_FS_FPS 4U
typedef struct {
  volatile uint32_t stage, error, sensor_id, i2c_error, failed_register;
  volatile uint32_t frames_captured, frames_queued, camera_errors, usb_errors;
  volatile uint32_t dcmipp_error, usb_active, streaming;
  volatile uint32_t usb_speed_mbps, source_first_word, payload_first_word;
  volatile uint32_t packets_completed, bytes_completed, frames_completed;
  volatile uint32_t short_transfers, transfer_status, payload_underflows;
  volatile uint32_t last_frame_bytes;
  volatile uint32_t ram_test_ok, ram_cr_before, ram_cr_after;
  volatile uint32_t ram_failed_address, ram_expected, ram_actual;
} WebcamDiagnostics;
extern WebcamDiagnostics webcam_diag;
/* Set to 1 in the debugger to isolate USB from sensor/capture problems. */
extern volatile uint32_t webcam_test_pattern;
void Webcam_MemorySecurityInit(void);
int Webcam_USBStart(void);
void Webcam_CameraInit(void);
void Webcam_CameraTask(void);
void Webcam_VideoTask(void);
const uint8_t *Webcam_AcquireFrame(void);
void Webcam_ReleaseFrame(void);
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
} CameraDiagnostics;
extern CameraDiagnostics camera_diag;
void Webcam_CSITraceIRQ(void);
void Webcam_DCMIPPTraceIRQ(void);
#endif
