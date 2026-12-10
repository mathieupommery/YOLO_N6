/* RAM-only YUY2 UVC producer using the USBX standalone video payload API. */
#include "webcam_usb.h"
#include "camera_webcam.h"
#include <string.h>
#define UVC_GET_LEN 0x85U /* UVC 1.1 request; not named by this USBX release. */
static UX_DEVICE_CLASS_VIDEO_STREAM *stream;
static const uint8_t *current_frame;
static uint32_t offset, next_frame_at;
static uint8_t frame_id, started;
static UCHAR probe[34],commit[34];
static uint32_t completed_frame_bytes;
static uint8_t completed_frame_id;
static uint32_t first_word(const uint8_t *p)
{return (uint32_t)p[0] | ((uint32_t)p[1]<<8) | ((uint32_t)p[2]<<16) | ((uint32_t)p[3]<<24); }
static uint32_t fps(void) {return _ux_system_slave->ux_system_slave_speed==UX_HIGH_SPEED_DEVICE ? WEBCAM_HS_FPS:WEBCAM_FS_FPS;}
static uint32_t payload_size(void) {return _ux_system_slave->ux_system_slave_speed==UX_HIGH_SPEED_DEVICE ? WEBCAM_USB_HS_MPS:WEBCAM_USB_FS_MPS;}
static void control_default(UCHAR *b)
{
  memset(b,0,34); b[0]=1; b[2]=1; b[3]=1;
  ux_utility_long_put(b+4,10000000U/fps());
  ux_utility_long_put(b+18,WEBCAM_FRAME_BYTES);
  ux_utility_long_put(b+22,payload_size());
  ux_utility_long_put(b+26,48000000);
  b[30]=3; b[31]=0x11; b[32]=0x10; b[33]=0x11;
}
VOID WebcamUVC_Activate(VOID *instance)
{(void)instance;webcam_diag.usb_active=1;
 webcam_diag.usb_speed_mbps=_ux_system_slave->ux_system_slave_speed==UX_HIGH_SPEED_DEVICE?480:12;
 control_default(probe);control_default(commit);}
VOID WebcamUVC_Deactivate(VOID *instance)
{
  (void)instance;stream=NULL;current_frame=NULL;started=0;
  Webcam_ReleaseFrame();webcam_diag.usb_active=0;webcam_diag.streaming=0;
}
VOID WebcamUVC_StreamChange(UX_DEVICE_CLASS_VIDEO_STREAM *s,ULONG alternate)
{
  Webcam_ReleaseFrame();current_frame=NULL;offset=0;started=0;
  completed_frame_bytes=0;completed_frame_id=0;
  stream=alternate ? s:NULL;next_frame_at=HAL_GetTick();
  webcam_diag.streaming=alternate ? 1:0;
}
VOID WebcamUVC_StreamPayloadDone(UX_DEVICE_CLASS_VIDEO_STREAM *s,ULONG length)
{
  UX_SLAVE_TRANSFER *t=&s->ux_device_class_video_stream_endpoint->ux_slave_endpoint_transfer_request;
  const UCHAR *p=t->ux_slave_transfer_request_data_pointer;
  webcam_diag.packets_completed++;
  webcam_diag.bytes_completed+=length;
  webcam_diag.transfer_status=t->ux_slave_transfer_request_completion_code;
  webcam_diag.payload_underflows=s->ux_device_class_video_stream_buffer_error_count;
  if(length!=t->ux_slave_transfer_request_requested_length) webcam_diag.short_transfers++;
  if(length>=2 && p[0]>=2 && p[0]<=length) {
    uint8_t fid=p[1]&1U;
    if(fid!=completed_frame_id) {completed_frame_bytes=0;completed_frame_id=fid;}
    completed_frame_bytes+=length-p[0];
    if(p[1]&2U) {
      webcam_diag.frames_completed++;
      webcam_diag.last_frame_bytes=completed_frame_bytes;
      completed_frame_bytes=0;
    }
  }
}
UINT WebcamUVC_StreamRequest(UX_DEVICE_CLASS_VIDEO_STREAM *s,UX_SLAVE_TRANSFER *t)
{
  (void)s;
  UCHAR *b=t->ux_slave_transfer_request_data_pointer;
  UINT request=t->ux_slave_transfer_request_setup[UX_SETUP_REQUEST];
  UINT selector=t->ux_slave_transfer_request_setup[UX_SETUP_VALUE+1];
  ULONG length=ux_utility_short_get(t->ux_slave_transfer_request_setup+UX_SETUP_LENGTH);
  if(selector!=1 && selector!=2) return UX_ERROR;
  UCHAR *control=selector==1 ? probe:commit;
  if(request==UX_DEVICE_CLASS_VIDEO_SET_CUR) {
    if(length<26 || length>34 || t->ux_slave_transfer_request_actual_length<length) return UX_ERROR;
    if(b[2]!=1 || b[3]!=1) return UX_ERROR;
    control_default(control);
    return UX_SUCCESS;
  }
  ULONG reply=34;
  switch(request) {
    case UX_DEVICE_CLASS_VIDEO_GET_CUR: memcpy(b,control,34);break;
    case UX_DEVICE_CLASS_VIDEO_GET_MIN:
    case UX_DEVICE_CLASS_VIDEO_GET_MAX:
    case UX_DEVICE_CLASS_VIDEO_GET_DEF: control_default(b);break;
    case UX_DEVICE_CLASS_VIDEO_GET_RES: memset(b,0,34);break;
    case UVC_GET_LEN: b[0]=34;b[1]=0;reply=2;break;
    case UX_DEVICE_CLASS_VIDEO_GET_INFO: b[0]=3;reply=1;break;
    default:return UX_ERROR;
  }
  if(reply>length) reply=length;
  return ux_device_stack_transfer_request(t,reply,length);
}
ULONG WebcamUVC_StreamGetMaxPayloadBufferSize(VOID)
{return WEBCAM_USB_FS_MPS>WEBCAM_USB_HS_MPS ? WEBCAM_USB_FS_MPS:WEBCAM_USB_HS_MPS;}

void Webcam_VideoTask(void)
{
  if(!stream) return;
  for(unsigned n=0;n<WEBCAM_USB_PACKET_COUNT;n++) {
    UCHAR *dst;ULONG capacity;
    if(ux_device_class_video_write_payload_get(stream,&dst,&capacity)!=UX_SUCCESS) break;
    uint32_t limit=payload_size();
    if(limit>capacity) limit=capacity;
    if(limit<3) {webcam_diag.usb_errors++;return;}
    if(!current_frame && (int32_t)(HAL_GetTick()-next_frame_at)>=0) {
      current_frame=Webcam_AcquireFrame();
      if(current_frame) {offset=0;frame_id^=1;next_frame_at=HAL_GetTick()+1000/fps();
        webcam_diag.source_first_word=first_word(current_frame); }
    }
    dst[0]=2;dst[1]=0x80|frame_id;
    uint32_t bytes=0;
    if(current_frame) {
      bytes=WEBCAM_FRAME_BYTES-offset;
      if(bytes>limit-2) bytes=limit-2;
      memcpy(dst+2,current_frame+offset,bytes);
      if(offset==0 && bytes>=4) webcam_diag.payload_first_word=first_word(dst+2);
      if(offset+bytes==WEBCAM_FRAME_BYTES) dst[1]|=2;
    }
    if(ux_device_class_video_write_payload_commit(stream,bytes+2)!=UX_SUCCESS) {webcam_diag.usb_errors++;break;}
    offset+=bytes;
    if(current_frame && offset==WEBCAM_FRAME_BYTES) {
      current_frame=NULL;Webcam_ReleaseFrame();webcam_diag.frames_queued++;
    }
  }
  if(!started) {
    if(ux_device_class_video_transmission_start(stream)==UX_SUCCESS) started=1;
    else webcam_diag.usb_errors++;
  }
}
