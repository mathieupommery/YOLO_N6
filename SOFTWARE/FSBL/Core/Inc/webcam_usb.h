#ifndef WEBCAM_USB_H
#define WEBCAM_USB_H
#include "webcam_config.h"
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
uint8_t *WebcamUSB_Get_Device_Framework_Speed(uint8_t speed, ULONG *length);
uint8_t *WebcamUSB_Get_String_Framework(ULONG *length);
uint8_t *WebcamUSB_Get_Language_Id_Framework(ULONG *length);
uint16_t WebcamUSB_Get_Interface_Number(uint8_t c, uint8_t i);
uint16_t WebcamUSB_Get_Configuration_Number(uint8_t c, uint8_t i);
#endif
