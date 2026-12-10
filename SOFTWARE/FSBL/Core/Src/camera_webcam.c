/* FSBL RAM-only camera bring-up. Sensor tables: see ov5647_registers.h (GPL-2.0). */
#include "camera_webcam.h"
#include "ux_api.h"
#include "ux_dcd_stm32.h"
#include <string.h>

extern PCD_HandleTypeDef hpcd_USB_OTG_HS1;
extern I2C_HandleTypeDef hi2c3;
extern DCMIPP_HandleTypeDef hdcmipp;
WebcamDiagnostics webcam_diag;
CameraDiagnostics camera_diag;
volatile uint32_t webcam_test_pattern = 0;
/* Separate NOLOAD SRAM region: initialised only after its clock is enabled. */
static uint8_t frames[2][WEBCAM_FRAME_BYTES] __attribute__((section(".camera_buffers"),aligned(32)));
enum { FREE, CAPTURING, READY, TRANSMITTING };
static volatile uint32_t frame_state[2];
static volatile int capture_index = -1;
static int transmit_index = -1;
static uint32_t capture_started, next_capture;
static int camera_ok;
struct sensor_reg { uint16_t address; uint8_t value; };
#include "ov5647_registers.h"

static int sensor_write(uint16_t address, uint8_t value)
{
  if (HAL_I2C_Mem_Write(&hi2c3, 0x36U << 1, address,
      I2C_MEMADD_SIZE_16BIT, &value, 1, 100) != HAL_OK) {
    webcam_diag.failed_register = address;
    webcam_diag.i2c_error = HAL_I2C_GetError(&hi2c3);
    return -1;
  }
  return 0;
}
static uint32_t sensor_read_diag(uint16_t address)
{
  uint8_t value=0;
  if(HAL_I2C_Mem_Read(&hi2c3,0x36U<<1,address,I2C_MEMADD_SIZE_16BIT,&value,1,100)!=HAL_OK) {
    camera_diag.sensor_read_errors++; return 0xffffffffU;
  }
  return value;
}
void Webcam_CSITraceIRQ(void)
{
  if(camera_diag.frozen) return;
  uint32_t sr0=CSI->SR0;
  camera_diag.csi_irqs++;
  camera_diag.sr0_seen|=sr0;camera_diag.sr1_seen|=CSI->SR1;
  camera_diag.err1_seen|=CSI->ERR1;camera_diag.err2_seen|=CSI->ERR2;
  for(uint32_t vc=0;vc<4;vc++) {
    if(sr0 & (CSI_SR0_SOF0F<<vc)) camera_diag.sof[vc]++;
    if(sr0 & (CSI_SR0_EOF0F<<vc)) camera_diag.eof[vc]++;
  }
}
void Webcam_DCMIPPTraceIRQ(void)
{
  if(!camera_diag.frozen) camera_diag.dcmipp_irqs++;
}
static void camera_snapshot(void)
{
  uint32_t primask=__get_PRIMASK();__disable_irq();
  camera_diag.csi_cr=CSI->CR;camera_diag.csi_pcr=CSI->PCR;
  camera_diag.csi_pfcr=CSI->PFCR;camera_diag.csi_sr0=CSI->SR0;camera_diag.csi_sr1=CSI->SR1;
  camera_diag.sr0_seen|=CSI->SR0;camera_diag.sr1_seen|=CSI->SR1;
  camera_diag.err1_seen|=CSI->ERR1;camera_diag.err2_seen|=CSI->ERR2;
  camera_diag.dcmipp_cmsr1=DCMIPP->CMSR1;camera_diag.dcmipp_cmsr2=DCMIPP->CMSR2;
  camera_diag.pipe1_sr=DCMIPP->P1SR;camera_diag.pipe1_fscr=DCMIPP->P1FSCR;
  camera_diag.pipe1_fctcr=DCMIPP->P1FCTCR;camera_diag.pipe1_dst=DCMIPP->P1PPM0AR1;
  camera_diag.pipe_state=hdcmipp.PipeState[DCMIPP_PIPE1];
  camera_diag.frozen=1;__set_PRIMASK(primask);
}

static int sensor_table(const struct sensor_reg *r, size_t count)
{
  for (size_t i=0;i<count;i++) {
    /* Stream on only after all timing and receiver parameters are ready. */
    if (r[i].address == 0x0100 && r[i].value == 1) continue;
    if (sensor_write(r[i].address,r[i].value)) return -1;
    if (r[i].address == 0x0103) HAL_Delay(10);
  }
  return 0;
}

void Webcam_MemorySecurityInit(void)
{
  RIMC_MasterConfig_t master = {0};
  __HAL_RCC_RAMCFG_CLK_ENABLE();
  __HAL_RCC_AXISRAM3_MEM_CLK_ENABLE();
  webcam_diag.ram_cr_before=RAMCFG_SRAM3_AXI_S->CR;
  /* Clock gating and SRAM shutdown are separate controls on STM32N6.
     Same power-up operation as HAL_RAMCFG_EnableAXISRAM, without an extra handle. */
  CLEAR_BIT(RAMCFG_SRAM3_AXI_S->CR,RAMCFG_CR_SRAMSD);
  __DSB();
  webcam_diag.ram_cr_after=RAMCFG_SRAM3_AXI_S->CR;
  __HAL_RCC_RIFSC_CLK_ENABLE();
  master.MasterCID = RIF_CID_1;
  master.SecPriv = RIF_ATTRIBUTE_SEC | RIF_ATTRIBUTE_PRIV;
  HAL_RIF_RIMC_ConfigMasterAttributes(RIF_MASTER_INDEX_DCMIPP,&master);
  HAL_RIF_RIMC_ConfigMasterAttributes(RIF_MASTER_INDEX_OTG1,&master);
  HAL_RIF_RISC_SetSlaveSecureAttributes(RIF_RISC_PERIPH_INDEX_CSI,master.SecPriv);
  HAL_RIF_RISC_SetSlaveSecureAttributes(RIF_RISC_PERIPH_INDEX_DCMIPP,master.SecPriv);
  HAL_RIF_RISC_SetSlaveSecureAttributes(RIF_RISC_PERIPH_INDEX_OTG1HS,master.SecPriv);
  HAL_RIF_RISC_SetSlaveSecureAttributes(RIF_RISC_PERIPH_INDEX_I2C3,master.SecPriv);
  /* Test the actual NOLOAD buffers with uncached volatile accesses before DMA.
     Two complementary address-dependent patterns catch failed writes and aliasing. */
  volatile uint32_t *ram=(volatile uint32_t *)(void *)frames;
  for(uint32_t pass=0;pass<2;pass++) {
    uint32_t seed=pass ? 0x5A5A5A5AU:0xA5A5A5A5U;
    for(uint32_t i=0;i<sizeof frames/sizeof(uint32_t);i++) ram[i]=seed^i;
    __DSB();
    for(uint32_t i=0;i<sizeof frames/sizeof(uint32_t);i++) {
      uint32_t actual=ram[i],expected=seed^i;
      if(actual!=expected) {
        webcam_diag.ram_failed_address=(uint32_t)&ram[i];
        webcam_diag.ram_expected=expected;webcam_diag.ram_actual=actual;
        webcam_diag.error=12;
        Error_Handler();
      }
    }
  }
  webcam_diag.ram_test_ok=1;
  memset(frames,0,sizeof frames);
  __DSB();
  webcam_diag.stage = 1;
}

int Webcam_USBStart(void)
{
  if (HAL_PCDEx_SetRxFiFo(&hpcd_USB_OTG_HS1,256) != HAL_OK ||
      HAL_PCDEx_SetTxFiFo(&hpcd_USB_OTG_HS1,0,64) != HAL_OK ||
      HAL_PCDEx_SetTxFiFo(&hpcd_USB_OTG_HS1,1,256) != HAL_OK) return -1;
  if (_ux_dcd_stm32_initialize((ULONG)USB1_OTG_HS,(ULONG)&hpcd_USB_OTG_HS1) != UX_SUCCESS) return -1;
  if (HAL_PCD_Start(&hpcd_USB_OTG_HS1) != HAL_OK) return -1;
  return 0;
}

static int camera_bus_init(void)
{
  /* GPIO and I2C3 are initialised once by CubeMX in main.c. */
  HAL_GPIO_WritePin(GPIOF,GPIO_PIN_15,GPIO_PIN_RESET);
  HAL_Delay(5);
  HAL_GPIO_WritePin(GPIOF,GPIO_PIN_15,GPIO_PIN_SET);
  HAL_Delay(25);
  return HAL_I2C_GetState(&hi2c3)==HAL_I2C_STATE_READY ? 0:-1;
}

static int receiver_init(void)
{
  DCMIPP_RawBayer2RGBConfTypeDef bayer={0};
  DCMIPP_DownsizeTypeDef down={0};
  /* BT.601 limited-range YUY2; matrix rows in this ISP are Cr,Y,Cb. */
  DCMIPP_ColorConversionConfTypeDef yuv={
    .ClampOutputSamples=ENABLE,.OutputSamplesType=DCMIPP_CLAMP_YUV,
    .RR=112,.RG=-94,.RB=-18,.RA=128,
    .GR=66,.GG=129,.GB=25,.GA=16,
    .BR=-38,.BG=-74,.BB=112,.BA=128};
  /* CSI, pipe and interrupts are configured once by MX_DCMIPP_Init/MSP. */
#define CHECK(x) do {if((x)!=HAL_OK) return -1;} while(0)
  bayer.RawBayerType=DCMIPP_RAWBAYER_BGGR;
  CHECK(HAL_DCMIPP_PIPE_SetISPRawBayer2RGBConfig(&hdcmipp,DCMIPP_PIPE1,&bayer));
  CHECK(HAL_DCMIPP_PIPE_EnableISPRawBayer2RGB(&hdcmipp,DCMIPP_PIPE1));
  CHECK(HAL_DCMIPP_PIPE_EnableGammaConversion(&hdcmipp,DCMIPP_PIPE1));
  down.HSize=WEBCAM_WIDTH; down.VSize=WEBCAM_HEIGHT;
  down.HRatio=16384; down.VRatio=16384; /* 8192 * input / output */
  down.HDivFactor=511; down.VDivFactor=511; /* floor((1024*8192-1)/ratio) */
  CHECK(HAL_DCMIPP_PIPE_SetDownsizeConfig(&hdcmipp,DCMIPP_PIPE1,&down));
  CHECK(HAL_DCMIPP_PIPE_EnableDownsize(&hdcmipp,DCMIPP_PIPE1));
  CHECK(HAL_DCMIPP_PIPE_SetYUVConversionConfig(&hdcmipp,DCMIPP_PIPE1,&yuv));
  CHECK(HAL_DCMIPP_PIPE_EnableYUVConversion(&hdcmipp,DCMIPP_PIPE1));
  return 0;
#undef CHECK
}

void Webcam_CameraInit(void)
{
  uint8_t id[2]={0};
  webcam_diag.stage=2;
  if(camera_bus_init()) {webcam_diag.error=1;return;}
  if(HAL_I2C_Mem_Read(&hi2c3,0x36U<<1,0x300a,I2C_MEMADD_SIZE_16BIT,id,2,100)!=HAL_OK) {
    webcam_diag.error=2;webcam_diag.i2c_error=HAL_I2C_GetError(&hi2c3);return;
  }
  webcam_diag.sensor_id=((uint32_t)id[0]<<8)|id[1];
  if(webcam_diag.sensor_id!=0x5647) {webcam_diag.error=3;return;}
  webcam_diag.stage=3;
  /* Match the Linux OV5647 power-on sequence: output enables and LP-11
     precede the common/mode tables, which deliberately clear 3000..3002. */
  const struct sensor_reg power_on[]={
    {0x3000,0x0f},{0x3001,0xff},{0x3002,0xe4},
    {0x4800,0x25},{0x4202,0x0f},{0x300d,0x01}};
  if(sensor_table(power_on,sizeof power_on/sizeof power_on[0])) {webcam_diag.error=4;return;}
  HAL_Delay(5);
  if(sensor_table(ov5647_common_regs,sizeof ov5647_common_regs/sizeof ov5647_common_regs[0]) ||
     sensor_table(ov5647_640x480_10bpp,sizeof ov5647_640x480_10bpp/sizeof ov5647_640x480_10bpp[0])) {
    webcam_diag.error=4;return;
  }
  /* 55 MHz pixel rate, HTS=1852, VTS=1980 -> ~15 fps; manual initial exposure/gain. */
  const struct sensor_reg timing[]={
    {0x380c,0x07},{0x380d,0x3c},{0x380e,0x07},{0x380f,0xbc},
    {0x3503,0x03},{0x3500,0x00},{0x3501,0x30},{0x3502,0x00},
    {0x350a,0x00},{0x350b,0x20},{0x4814,0x00}};
  if(sensor_table(timing,sizeof timing/sizeof timing[0])) {webcam_diag.error=4;return;}
  webcam_diag.stage=4;
  if(receiver_init()) {webcam_diag.error=5;return;}
  /* Leave software standby before releasing the MIPI stream, as in Linux. */
  if(sensor_write(0x0100,1) || sensor_write(0x4800,0x04) ||
     sensor_write(0x4202,0x00) || sensor_write(0x300d,0x00)) {webcam_diag.error=6;return;}
  camera_diag.sensor_oe0=sensor_read_diag(0x3000);
  camera_diag.sensor_oe1=sensor_read_diag(0x3001);
  camera_diag.sensor_oe2=sensor_read_diag(0x3002);
  camera_diag.sensor_stream=sensor_read_diag(0x0100);
  camera_diag.sensor_mipi=sensor_read_diag(0x4800);
  camera_diag.sensor_pad=sensor_read_diag(0x300d);
  camera_diag.sensor_frame_off=sensor_read_diag(0x4202);
  camera_diag.csi_clock_hz=HAL_RCCEx_GetPeriphCLKFreq(RCC_PERIPHCLK_CSI);
  camera_diag.dcmipp_clock_hz=HAL_RCCEx_GetPeriphCLKFreq(RCC_PERIPHCLK_DCMIPP);
  __HAL_DCMIPP_CSI_ENABLE_IT(CSI,DCMIPP_CSI_IT_SOF0|DCMIPP_CSI_IT_SOF1|DCMIPP_CSI_IT_SOF2|DCMIPP_CSI_IT_SOF3|
                                DCMIPP_CSI_IT_EOF0|DCMIPP_CSI_IT_EOF1|DCMIPP_CSI_IT_EOF2|DCMIPP_CSI_IT_EOF3);
  camera_ok=1; webcam_diag.stage=5;
}

static void pattern(uint8_t *dst)
{
  static const uint8_t bars[8][3]={{235,128,128},{210,16,146},{170,166,16},{145,54,34},
                                {106,202,222},{81,90,240},{41,240,110},{16,128,128}};
  for(unsigned y=0;y<WEBCAM_HEIGHT;y++) for(unsigned x=0;x<WEBCAM_WIDTH;x+=2) {
    const uint8_t *c=bars[x/(WEBCAM_WIDTH/8)];
    *dst++=c[0];*dst++=c[1];*dst++=c[0];*dst++=c[2];
  }
}
void Webcam_CameraTask(void)
{
  uint32_t now=HAL_GetTick();
  if(capture_index>=0) {
    if(frame_state[capture_index]==CAPTURING && now-capture_started<1000) return;
    /* A completed snapshot is already READY in the HAL. Keep CSI running:
       stopping its VC per frame can block the standalone USB service loop. */
    if(frame_state[capture_index]==CAPTURING) {
      camera_snapshot(); /* Preserve receiver evidence before Stop/reset erases it. */
      webcam_diag.camera_errors++;webcam_diag.error=7;camera_ok=0;
      camera_diag.stop_status=HAL_DCMIPP_CSI_PIPE_Stop(&hdcmipp,DCMIPP_PIPE1,DCMIPP_VIRTUAL_CHANNEL0);
      if(camera_diag.stop_status!=HAL_OK) {
        webcam_diag.error=8;
        /* Force capture off before releasing its DMA destination. */
        HAL_NVIC_DisableIRQ(DCMIPP_IRQn); HAL_NVIC_DisableIRQ(CSI_IRQn);
        __HAL_RCC_DCMIPP_FORCE_RESET(); __HAL_RCC_CSI_FORCE_RESET();
        __HAL_RCC_DCMIPP_RELEASE_RESET(); __HAL_RCC_CSI_RELEASE_RESET();
      }
      frame_state[capture_index]=FREE;
    }
    capture_index=-1;
  }
  if((int32_t)(now-next_capture)<0 || (!camera_ok && !webcam_test_pattern)) return;
  for(int i=0;i<2;i++) if(frame_state[i]==FREE) {
    next_capture=now+(webcam_test_pattern ? 67U:1U);
    if(webcam_test_pattern) {pattern(frames[i]);__DMB();frame_state[i]=READY;return;}
    capture_index=i; frame_state[i]=CAPTURING; capture_started=now;
    if(HAL_DCMIPP_CSI_PIPE_Start(&hdcmipp,DCMIPP_PIPE1,DCMIPP_VIRTUAL_CHANNEL0,
         (uint32_t)frames[i],DCMIPP_MODE_SNAPSHOT)!=HAL_OK) {
      frame_state[i]=FREE;capture_index=-1;webcam_diag.error=9;webcam_diag.camera_errors++;
    }
    return;
  }
}
const uint8_t *Webcam_AcquireFrame(void)
{
  if(transmit_index>=0) return frames[transmit_index];
  for(int i=0;i<2;i++) if(frame_state[i]==READY && i!=capture_index) {
    frame_state[i]=TRANSMITTING;__DMB();transmit_index=i;return frames[i];
  }
  return NULL;
}
void Webcam_ReleaseFrame(void)
{
  if(transmit_index>=0) {__DMB();frame_state[transmit_index]=FREE;transmit_index=-1;}
}
void HAL_DCMIPP_PIPE_FrameEventCallback(DCMIPP_HandleTypeDef *h,uint32_t pipe)
{
  if(h==&hdcmipp && pipe==DCMIPP_PIPE1 && capture_index>=0) {
    __DMB();frame_state[capture_index]=READY;webcam_diag.frames_captured++;
  }
}
void HAL_DCMIPP_PIPE_ErrorCallback(DCMIPP_HandleTypeDef *h,uint32_t pipe)
{(void)pipe;webcam_diag.dcmipp_error=h->ErrorCode;webcam_diag.camera_errors++;}
void HAL_DCMIPP_ErrorCallback(DCMIPP_HandleTypeDef *h)
{webcam_diag.dcmipp_error=h->ErrorCode;webcam_diag.camera_errors++;}
