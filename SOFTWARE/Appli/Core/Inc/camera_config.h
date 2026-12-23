#ifndef CAMERA_CONFIG_H
#define CAMERA_CONFIG_H
/* Application geometry is independent of USBX. Match the future ST model. */
/* 0: AI only. Skip OTG/USBX setup, PIPE1 snapshots and both YUY2 buffers. */
#ifndef CAMERA_ENABLE_USB
#define CAMERA_ENABLE_USB 1
#endif
/* 0: CPU rectangles on hardware-captured YUY2; 1 requires a real NemaGFX GPU2D adapter. */
#define CAMERA_RENDER_BACKEND 0
/* 1 = Raspberry Pi Camera V2, 0 = OV5647. Adapter le CSI dans CubeMX. */
#ifndef CAMERA_USE_IMX219
#define CAMERA_USE_IMX219 1
#endif
#if CAMERA_USE_IMX219
#define CAMERA_SENSOR_WIDTH 1640U
#define CAMERA_SENSOR_HEIGHT 1232U
#define CAMERA_SENSOR_FPS 60U
#else
#define CAMERA_SENSOR_WIDTH 640U
#define CAMERA_SENSOR_HEIGHT 480U
#ifndef CAMERA_SENSOR_FPS
#define CAMERA_SENSOR_FPS 60U
#endif
#endif
/* Gain numérique du Bayer avant dématriçage, commun à YOLO et à la webcam.
 * 0 = gain unitaire, 1 = x2, 2 = x4 (intérieur), 3 = x8. */
#define CAMERA_ISP_GAIN_SHIFT 2U
#define CAMERA_WIDTH 320U
#define CAMERA_HEIGHT 320U
#define CAMERA_ACTIVE_HEIGHT 240U
#define CAMERA_PAD_TOP 40U
#define CAMERA_PAD_VALUE 114U /* Provisional; must match model preprocessing. */
#define CAMERA_AI_WIDTH 256U
#define CAMERA_AI_HEIGHT 256U
#if CAMERA_SENSOR_FPS == 60U
#define CAMERA_AI_ACTIVE_HEIGHT CAMERA_AI_HEIGHT
#define CAMERA_AI_PAD_TOP 0U
/* Projection du carré central sur le flux USB 320x240 avec marges. */
#define CAMERA_AI_VIEW_SIZE CAMERA_ACTIVE_HEIGHT
#define CAMERA_AI_VIEW_X ((CAMERA_WIDTH-CAMERA_AI_VIEW_SIZE)/2U)
#define CAMERA_AI_VIEW_Y CAMERA_PAD_TOP
#elif CAMERA_SENSOR_FPS == 90U
#define CAMERA_AI_ACTIVE_HEIGHT 192U
#define CAMERA_AI_PAD_TOP 32U
#define CAMERA_AI_VIEW_SIZE CAMERA_WIDTH
#define CAMERA_AI_VIEW_X 0U
#define CAMERA_AI_VIEW_Y 0U
#else
#error "OV5647: select 60 or 90 fps"
#endif
#define CAMERA_RGB_PITCH (CAMERA_AI_WIDTH * 3U)
#define CAMERA_RGB_BYTES (CAMERA_RGB_PITCH * CAMERA_AI_HEIGHT)
#define CAMERA_YUY2_PITCH (CAMERA_WIDTH * 2U)
#define CAMERA_YUY2_BYTES (CAMERA_YUY2_PITCH * CAMERA_HEIGHT)
#define CAMERA_MAX_DETECTIONS 32U
/* Compatibility names used by the retained USB diagnostics/descriptors. */
#define WEBCAM_WIDTH CAMERA_WIDTH
#define WEBCAM_HEIGHT CAMERA_HEIGHT
#define WEBCAM_FRAME_BYTES CAMERA_YUY2_BYTES
#define WEBCAM_SENSOR_FPS CAMERA_SENSOR_FPS
#endif
