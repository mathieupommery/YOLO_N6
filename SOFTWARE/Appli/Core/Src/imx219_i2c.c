// SPDX-License-Identifier: GPL-2.0-only
// Profil derive de raspberrypi/linux rpi-6.12.y, drivers/media/i2c/imx219.c
#include "imx219_i2c.h"
#include "camera_app.h"
#include "i2c.h"

#define IMX_ADDR (0x10U << 1)
#define BASE_LINES 529U /* 10 ms at HTS=3448: one 100 Hz lighting cycle. */
#define BASE_GAIN  192U /* x4 */
#define MAX_GAIN   224U /* x8 noise ceiling */
/* Initial pre-gamma luma target, tune on the camera using imx_ae.target. */
volatile IMX219Exposure imx_ae = {.enabled=1U, .target=60U};
static int prepared;
static const struct { uint16_t reg; uint8_t value; } imx219_1640x1232_raw8[] = {
  /* Acces aux registres constructeur, puis reglages internes Sony. */
  {0x30eb,5}, {0x30eb,12}, {0x300a,255}, {0x300b,255}, {0x30eb,5}, {0x30eb,9},
  {0x455e,0}, {0x471e,0x4b}, {0x4767,0x0f}, {0x4750,0x14}, {0x4540,0},
  {0x47b4,0x14}, {0x4713,0x30}, {0x478b,0x10}, {0x478f,0x10},
  {0x4793,0x10}, {0x4797,0x0e}, {0x479b,0x0e},
  /* D-PHY automatique, oscillateur du module 24 MHz, 2 voies. */
  {0x0128,0}, {0x012a,0x18}, {0x012b,0}, {0x0114,1},
  /* VT = 182.4 Mpix/s. PLL de sortie = 24 / 3 * 114 = 912 Mbit/s/voie. */
  {0x0301,5}, {0x0303,1}, {0x0304,3}, {0x0305,3},
  {0x0306,0}, {0x0307,57}, {0x030b,1}, {0x030c,0}, {0x030d,114},
  /* Surface active complete, origine (0,0), fin incluse (3279,2463). */
  {0x0164,0}, {0x0165,0}, {0x0166,0x0c}, {0x0167,0xcf},
  {0x0168,0}, {0x0169,0}, {0x016a,0x09}, {0x016b,0x9f},
  {0x0170,1}, {0x0171,1}, {0x0172,0}, /* Pas de miroir, RGGB. */
  {0x0174,3}, {0x0175,3}, /* Binning analogique 2x2 en RAW8. */
  {0x016c,6}, {0x016d,0x68}, {0x016e,4}, {0x016f,0xd0},
  {0x0624,6}, {0x0625,0x68}, {0x0626,4}, {0x0627,0xd0},
  {0x018c,8}, {0x018d,8}, {0x0309,8}, /* RAW8 et diviseur OP. */
  /* Le binning analogique divise par 2 le VTS virtuel de 1764.
   * 182400000 / (3448 * 882) = 59.98 images/s. */
  {0x0162,0x0d}, {0x0163,0x78}, {0x0160,3}, {0x0161,0x72},
  {0x015a,BASE_LINES>>8}, {0x015b,BASE_LINES&255U},
  {0x0157,BASE_GAIN},
  {0x0158,1}, {0x0159,0} /* Gain numerique x1. */
};

static int write_reg(uint16_t reg, uint8_t value)
{
  if (HAL_I2C_Mem_Write(&hi2c3,IMX_ADDR,reg,I2C_MEMADD_SIZE_16BIT,&value,1,100)==HAL_OK)
    return 0;
  webcam_diag.failed_register=reg;
  webcam_diag.i2c_error=HAL_I2C_GetError(&hi2c3);
  return -1;
}

static int read_reg(uint16_t reg, uint8_t *data, uint16_t size)
{
  if (HAL_I2C_Mem_Read(&hi2c3,IMX_ADDR,reg,I2C_MEMADD_SIZE_16BIT,data,size,100)==HAL_OK)
    return 0;
  webcam_diag.failed_register=reg;
  webcam_diag.i2c_error=HAL_I2C_GetError(&hi2c3);
  camera_diag.sensor_read_errors++;
  return -1;
}

/* Appele en fin de MX_I2C3_Init avant MX_DCMIPP_Init. La breve sortie
 * de veille suivie du standby place le module en LP-11 avant le CSI. */
void IMX219_I2C_Prepare(void)
{
  uint8_t id[2];
  prepared=0;
  webcam_diag.stage=2;
  webcam_diag.failed_register=0;
  HAL_GPIO_WritePin(GPIOF,GPIO_PIN_15,GPIO_PIN_RESET);
  HAL_Delay(5);
  HAL_GPIO_WritePin(GPIOF,GPIO_PIN_15,GPIO_PIN_SET);
  HAL_Delay(25);
  if (read_reg(0,id,2)) { webcam_diag.error=2; return; }
  webcam_diag.sensor_id=((uint32_t)id[0]<<8)|id[1];
  if (webcam_diag.sensor_id!=0x0219U) { webcam_diag.error=3; return; }
  if (write_reg(0x0100,1)) { webcam_diag.error=4; return; }
  HAL_Delay(1);
  if (write_reg(0x0100,0)) { webcam_diag.error=4; return; }
  HAL_Delay(2);
  prepared=1;
}

int IMX219_I2C_Init(void)
{
  if (!prepared) IMX219_I2C_Prepare();
  if (!prepared) return -1;
  webcam_diag.stage=3;
  for (size_t i=0; i<sizeof imx219_1640x1232_raw8/sizeof imx219_1640x1232_raw8[0]; ++i) {
    if (write_reg(imx219_1640x1232_raw8[i].reg,imx219_1640x1232_raw8[i].value)) {
      webcam_diag.error=4;
      return -1;
    }
  }
  return 0;
}

int IMX219_I2C_Start(void)
{
  uint8_t timing[4], mode;
  if (write_reg(0x0100,1) || read_reg(0x0100,&mode,1) || read_reg(0x0160,timing,4)) {
    webcam_diag.error=6;
    return -1;
  }
  camera_diag.sensor_stream=mode;
  camera_diag.sensor_vts=(timing[0]<<8)|timing[1];
  camera_diag.sensor_hts=(timing[2]<<8)|timing[3];
  if (!(mode & 1U)) { webcam_diag.error=6; return -1; }
  imx_ae.lines=BASE_LINES;
  imx_ae.gain_code=BASE_GAIN;
  imx_ae.gain_x100=25600U/(256U-BASE_GAIN);
  imx_ae.exposure_us=BASE_LINES*camera_diag.sensor_hts*10U/1824U;
  return 0;
}

/* One adjustment per six frames, in foreground only. Keep 10 ms when
 * possible. Change one parameter at a time and never change HTS or VTS.
 * limit: 1 = minimum exposure, 2 = maximum exposure and gain. */
void IMX219_AutoExposure(uint32_t luma)
{
  imx_ae.luma=luma;
  imx_ae.limit=0;
  uint32_t vts=camera_diag.sensor_vts, hts=camera_diag.sensor_hts;
  if (!imx_ae.enabled || vts<=BASE_LINES+4U || vts>1764U || !hts) return;
  int target=(int)imx_ae.target;
  if (target<16 || target>235) return;
  int error=target-(int)luma;
  if (error>=-6 && error<=6) return;
  /* Half correction, limited to +/-25% of the current exposure. */
  int ratio=256+128*error/target;
  if (ratio<192) ratio=192;
  if (ratio>320) ratio=320;
  uint32_t lines=imx_ae.lines, gain=imx_ae.gain_code;
  uint32_t old_lines=lines, old_gain=gain;
  if (error>0) {
    if (lines<BASE_LINES || gain==MAX_GAIN) {
      uint32_t cap=lines<BASE_LINES ? BASE_LINES : vts-4U;
      lines=(lines*(uint32_t)ratio+255U)/256U;
      if (lines>cap) lines=cap;
    } else {
      gain=256U-(256U-gain)*256U/(uint32_t)ratio;
      if (gain>MAX_GAIN) gain=MAX_GAIN;
    }
  } else if (lines>BASE_LINES || !gain) {
    uint32_t floor_lines=lines>BASE_LINES ? BASE_LINES : 4U;
    lines=lines*(uint32_t)ratio/256U;
    if (lines<floor_lines) lines=floor_lines;
  } else {
    uint32_t divisor=((256U-gain)*256U+(uint32_t)ratio-1U)/(uint32_t)ratio;
    gain=divisor>=256U ? 0U : 256U-divisor;
  }
  if (lines==old_lines && gain==old_gain) {
    imx_ae.limit=error>0 ? 2U : 1U;
    return;
  }
  uint8_t data[2]={(uint8_t)(lines>>8),(uint8_t)lines};
  uint16_t reg=0x015a, len=2;
  if (gain!=old_gain) { reg=0x0157; data[0]=(uint8_t)gain; len=1; }
  if (HAL_I2C_Mem_Write(&hi2c3,IMX_ADDR,reg,I2C_MEMADD_SIZE_16BIT,data,len,3)!=HAL_OK) {
    imx_ae.errors++;
    imx_ae.last_error=HAL_I2C_GetError(&hi2c3);
    webcam_diag.failed_register=reg;
    return;
  }
  imx_ae.lines=lines;
  imx_ae.exposure_us=(uint32_t)((uint64_t)lines*hts*10U/1824U);
  imx_ae.gain_code=gain;
  imx_ae.gain_x100=25600U/(256U-gain);
  imx_ae.updates++;
}
