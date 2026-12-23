/* RAM-only YUY2 UVC producer using the USBX standalone video payload API. */
#include "camera_usb.h"
#include "camera_app.h"
#include "ux_device_video.h"
extern PCD_HandleTypeDef hpcd_USB_OTG_HS1;
#include <string.h>
#define UVC_GET_LEN 0x85U /* UVC 1.1 request; not named by this USBX release. */
static UX_DEVICE_CLASS_VIDEO_STREAM *stream;
static const uint8_t *current_frame;
static uint32_t offset, next_frame_at, frame_fraction;
static uint8_t frame_id, started, frame_busy;
static UCHAR probe[34],commit[34];
static uint32_t completed_frame_bytes;
static uint8_t completed_frame_id;
static uint32_t last_payload_cycle, last_payload_tick;
static uint8_t payload_time_valid;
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
  frame_busy=0;webcam_diag.usb_active=0;webcam_diag.streaming=0;
}
VOID WebcamUVC_StreamChange(UX_DEVICE_CLASS_VIDEO_STREAM *s,ULONG alternate)
{
  frame_busy=0;current_frame=NULL;offset=0;started=0;
  completed_frame_bytes=0;completed_frame_id=0;
  payload_time_valid=0;
  stream=alternate ? s:NULL;next_frame_at=HAL_GetTick();frame_fraction=0;
  webcam_diag.streaming=alternate ? 1:0;
}
VOID WebcamUVC_StreamPayloadDone(UX_DEVICE_CLASS_VIDEO_STREAM *s,ULONG length)
{
  /* Callback observation interval, NOT an IRQ timestamp or DMA start time.
   * Ignore long stream interruptions so CYCCNT wrap cannot corrupt averages.
   */
  uint32_t cycle = Profile_WallClock(), tick = HAL_GetTick();
  if (payload_time_valid && tick - last_payload_tick < 1000U)
    Camera_TimingRecord(CAMERA_TIME_GAP, cycle - last_payload_cycle);
  last_payload_cycle = cycle; last_payload_tick = tick; payload_time_valid = 1;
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
      frame_busy=0;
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

int Camera_USB_CanSubmit(void)
{return stream!=NULL && !frame_busy && (int32_t)(HAL_GetTick()-next_frame_at)>=0;}
int Camera_USB_Busy(void) {return frame_busy;}
int Camera_USB_Submit(const uint8_t *yuy2)
{
  if(!Camera_USB_CanSubmit() || !yuy2) return -1;
  current_frame=yuy2; offset=0; frame_id^=1; frame_busy=1;
  /* Keep the UVC cadence (33/33/34 ms at 30 Hz) without accumulating jitter. */
  uint32_t rate=fps(), now=HAL_GetTick();
  frame_fraction+=1000U;
  uint32_t period=frame_fraction/rate;
  frame_fraction%=rate;
  if(now-next_frame_at>=period) next_frame_at=now;
  next_frame_at+=period;
  webcam_diag.source_first_word=first_word(yuy2);
  return 0;
}
void Camera_USB_Task(void)
{
  if(!stream) return;
  for(unsigned n=0;n<USBD_VIDEO_PAYLOAD_BUFFER_NUMBER;n++) {
    UCHAR *dst;ULONG capacity;
    if(ux_device_class_video_write_payload_get(stream,&dst,&capacity)!=UX_SUCCESS) break;
    uint32_t limit=payload_size();
    if(limit>capacity) limit=capacity;
    if(limit<3) {webcam_diag.usb_errors++;return;}
    dst[0]=2;dst[1]=0x80|frame_id;
    uint32_t bytes=0;
    if(current_frame) {
      bytes=WEBCAM_FRAME_BYTES-offset;
      if(bytes>limit-2) bytes=limit-2;
      uint32_t copy_start = DWT->CYCCNT;
      memcpy(dst+2,current_frame+offset,bytes);
      Camera_TimingRecord(CAMERA_TIME_COPY, DWT->CYCCNT - copy_start);
      if(offset==0 && bytes>=4) webcam_diag.payload_first_word=first_word(dst+2);
      if(offset+bytes==WEBCAM_FRAME_BYTES) dst[1]|=2;
    }
    if(ux_device_class_video_write_payload_commit(stream,bytes+2)!=UX_SUCCESS) {webcam_diag.usb_errors++;break;}
    offset+=bytes;
    if(current_frame && offset==WEBCAM_FRAME_BYTES) {
      current_frame=NULL;webcam_diag.frames_queued++;
    }
  }
  if(!started) {
    if(ux_device_class_video_transmission_start(stream)==UX_SUCCESS) {
      started=1;
      ux_system_tasks_run(); /* Prime EP1 before the first wait. */
    }
    else webcam_diag.usb_errors++;
  }
}

void Camera_USB_PreparePHY(void)
{
  /* The generator does not select FSEL for this embedded PHY. This is a
     register supplement to HAL_PCD_MspInit, not a second PCD initialization.
     Register access requires the controller clock before the generated block. */
  __HAL_RCC_USB1_OTG_HS_CLK_ENABLE();
  MODIFY_REG(USB1_HS_PHYC->USBPHYC_CR, USB_USBPHYC_CR_FSEL,
             2U << USB_USBPHYC_CR_FSEL_Pos); /* HSE/2 = 24 MHz */
}

/* EP0 diagnostics remain readable after Windows stops retrying. */
volatile struct {
  uint32_t resets, enum_done, setups, get_device, set_address, set_config;
  uint32_t last_setup, last_length, reply_length, reply_dma;
  uint8_t device_descriptor[18];
} usb_enum_diag;

int Camera_USB_TraceSetup(void)
{
  const PCD_HandleTypeDef *pcd = &hpcd_USB_OTG_HS1;
  const uint32_t flags = pcd->Instance->GINTSTS;
  if (flags & USB_OTG_GINTSTS_USBRST) usb_enum_diag.resets++;
  if (flags & USB_OTG_GINTSTS_ENUMDNE) usb_enum_diag.enum_done++;
  if (!(flags & USB_OTG_GINTSTS_OEPINT)) return 0;
  const uintptr_t USBx_BASE = (uintptr_t)pcd->Instance;
  if (!(USBx_OUTEP(0)->DOEPINT & USB_OTG_DOEPINT_STUP)) return 0;
  uint32_t request = pcd->Setup[0];
  usb_enum_diag.setups++;
  usb_enum_diag.last_setup = request;
  usb_enum_diag.last_length = pcd->Setup[1] >> 16;
  if ((request & 0xffffU)==0x0500U) usb_enum_diag.set_address++;
  if ((request & 0xffffU)==0x0900U) usb_enum_diag.set_config++;
  if (request!=0x01000680U) return 0;
  usb_enum_diag.get_device++;
  return 1;
}

void Camera_USB_TraceReply(void)
{
  const PCD_EPTypeDef *ep = &hpcd_USB_OTG_HS1.IN_ep[0];
  usb_enum_diag.reply_length = ep->xfer_len;
  usb_enum_diag.reply_dma = ep->dma_addr;
  if (ep->xfer_buff && ep->xfer_len >= 18U)
    for (unsigned i=0; i<18; ++i) usb_enum_diag.device_descriptor[i]=ep->xfer_buff[i];
}

int Camera_USB_Start(void) {
  if (!_ux_system_slave ||
      _ux_system_slave->ux_system_slave_dcd.ux_slave_dcd_status != UX_DCD_STATUS_OPERATIONAL)
    return -1;
	/* 128 + 64 + 768 = 960 words. EP1 holds one full HS microframe. */
	if (HAL_PCDEx_SetRxFiFo(&hpcd_USB_OTG_HS1, 128) != HAL_OK
			|| HAL_PCDEx_SetTxFiFo(&hpcd_USB_OTG_HS1, 0, 64) != HAL_OK
			|| HAL_PCDEx_SetTxFiFo(&hpcd_USB_OTG_HS1, USBD_VIDEO_EPIN_ADDR & 0x7fU,
                (USBD_VIDEO_EPIN_HS_MPS + 3U) / 4U) != HAL_OK)
		return -1;
	if (HAL_PCD_Start(&hpcd_USB_OTG_HS1) != HAL_OK)
		return -1;
	return 0;
}

/* Fix two generator fields without replacing the CubeMX descriptor builder.
 * UVC frame size is in bytes; HS wMaxPacketSize encodes transactions, not
 * the total payload size (3072 bytes must be encoded as 0x1400).
 */
void Camera_USB_FixDescriptors(uint8_t *data, ULONG length, uint8_t speed)
{
  for (ULONG offset = 0; offset + 2U <= length; ) {
    uint8_t *d = data + offset;
    uint8_t size = d[0];
    if (size < 2U || offset + size > length) break;
    if (d[1] == 0x24U && size >= 21U && d[2] == 0x05U)
      ux_utility_long_put(d + 17, WEBCAM_FRAME_BYTES);
    if (d[1] == 0x05U && size >= 7U && d[2] == USBD_VIDEO_EPIN_ADDR &&
        speed == USBD_HIGH_SPEED) {
      uint32_t bytes = USBD_VIDEO_EPIN_HS_MPS;
      uint32_t transactions = (bytes + 1023U) / 1024U;
      uint32_t packet = (bytes + transactions - 1U) / transactions;
      ux_utility_short_put(d + 4, packet | ((transactions - 1U) << 11));
    }
    offset += size;
  }
}
