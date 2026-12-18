#ifndef CAMERA_USB_H
#define CAMERA_USB_H
#include "camera_config.h"
#include "ux_device_descriptors.h"
#define WEBCAM_USB_HS_MPS USBD_VIDEO_EPIN_HS_MPS
#define WEBCAM_USB_FS_MPS USBD_VIDEO_EPIN_FS_MPS
#define WEBCAM_HS_FPS UVC_CAM_FPS_HS
#define WEBCAM_FS_FPS UVC_CAM_FPS_FS
#include "ux_api.h"
#include "ux_device_class_video.h"
#include "ux_device_stack.h"
#include <stdint.h>
VOID WebcamUVC_Activate(VOID *instance);
VOID WebcamUVC_Deactivate(VOID *instance);
VOID WebcamUVC_StreamChange(UX_DEVICE_CLASS_VIDEO_STREAM *s, ULONG alt);
VOID WebcamUVC_StreamPayloadDone(UX_DEVICE_CLASS_VIDEO_STREAM *s, ULONG length);
UINT WebcamUVC_StreamRequest(UX_DEVICE_CLASS_VIDEO_STREAM *s, UX_SLAVE_TRANSFER *t);
ULONG WebcamUVC_StreamGetMaxPayloadBufferSize(VOID);
int Camera_USB_Start(void);
int Camera_USB_TraceSetup(void);
void Camera_USB_TraceReply(void);
void Camera_USB_Task(void);
int Camera_USB_CanSubmit(void);
int Camera_USB_Submit(const uint8_t *yuy2);
int Camera_USB_Busy(void);
void Camera_USB_PreparePHY(void);
void Camera_USB_FixDescriptors(uint8_t *data, ULONG length, uint8_t speed);
#endif
