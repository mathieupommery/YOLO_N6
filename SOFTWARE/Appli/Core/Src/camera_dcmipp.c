#include "camera_dcmipp.h"
#include "camera_csi.h"
#include "camera_app.h"
extern DCMIPP_HandleTypeDef hdcmipp;

#if CAMERA_USE_IMX219
volatile CameraWhiteBalance camera_awb = {.enabled=1U,.red_q7=128U,.blue_q7=128U};

static uint32_t channel_mean(uint8_t module)
{
  /* P1ST1SR.ACCU contains sum / 256. The 1232 x 1232 ROI has 5929 groups. */
  const uint32_t groups=CAMERA_SENSOR_HEIGHT*CAMERA_SENSOR_HEIGHT/256U;
  uint32_t accu=0;
  HAL_DCMIPP_PIPE_GetISPAccumulatedStatisticsCounter(&hdcmipp, DCMIPP_PIPE1, module, &accu);
  return (accu+groups/2U)/groups;
}

/* Statistics include the current gains. Correct the residual colour cast
 * gradually, with a dead band and a maximum step of 8/128 per update. */
static uint32_t balance_gain(int gain, int channel, int green)
{
  int error=green-channel;
  if (error>=-2 && error<=2) return gain;
  int step=gain*error/(4*channel);
  if (step==0) step=error>0 ? 1 : -1;
  if (step>8) step=8;
  if (step< -8) step=-8;
  gain+=step;
  if (gain<80) return 80U;
  if (gain>320) return 320U;
  return gain>255 ? (uint32_t)gain & ~1U : (uint32_t)gain;
}

uint32_t Camera_DCMIPP_UpdateWhiteBalance(void)
{
  uint32_t r=channel_mean(DCMIPP_STATEXT_MODULE1);
  uint32_t g=channel_mean(DCMIPP_STATEXT_MODULE2);
  uint32_t b=channel_mean(DCMIPP_STATEXT_MODULE3);
  camera_awb.red=r;
  camera_awb.green=g;
  camera_awb.blue=b;
  uint32_t luma=(r+2U*g+b+2U)/4U;
  /* Hold the last gains in darkness, clipping or strongly coloured scenes. */
  if (!camera_awb.enabled || g<12 || r<4 || b<4 || r>235 || g>235 || b>235 ||
      r>3U*g || b>3U*g || g>4U*r || g>4U*b) return luma;
  uint32_t red=balance_gain(camera_awb.red_q7,r,g);
  uint32_t blue=balance_gain(camera_awb.blue_q7,b,g);
  if (red==camera_awb.red_q7 && blue==camera_awb.blue_q7) return luma;
  /* Use one additional shift for gains >= 2.0 to fit 8-bit multipliers. */
  const DCMIPP_ExposureConfTypeDef gains={
    .MultiplierRed=red>>(red>255U), .ShiftRed=CAMERA_ISP_GAIN_SHIFT+(red>255U),
    .MultiplierGreen=128U, .ShiftGreen=CAMERA_ISP_GAIN_SHIFT,
    .MultiplierBlue=blue>>(blue>255U), .ShiftBlue=CAMERA_ISP_GAIN_SHIFT+(blue>255U)
  };
  if (HAL_DCMIPP_PIPE_SetISPExposureConfig(&hdcmipp,DCMIPP_PIPE1,&gains)==HAL_OK) {
    camera_awb.red_q7=red;
    camera_awb.blue_q7=blue;
    camera_awb.updates++;
  } else camera_awb.errors++;
  return luma;
}
#endif

static DCMIPP_DownsizeTypeDef resize_config(uint32_t src_w, uint32_t src_h,
                                               uint32_t width, uint32_t height)
{
  DCMIPP_DownsizeTypeDef ds = {0};
  ds.HSize=width;
  ds.VSize=height;
  ds.HRatio=((src_w-1U)*8192U)/(width-1U);
  ds.VRatio=((src_h-1U)*8192U)/(height-1U);
  ds.HDivFactor=1024U*width/src_w;
  ds.VDivFactor=1024U*height/src_h;
  return ds;
}

int Camera_DCMIPP_Init(void)
{
  /* MX_DCMIPP_Init owns CSI, packers and pitch. These complementary ISP
   * operations are not exposed by the installed CubeMX DCMIPP panel. */
  DCMIPP_RawBayer2RGBConfTypeDef bayer = {0};
  DCMIPP_DownsizeTypeDef ds = {0};
  DCMIPP_ColorConversionConfTypeDef yuv = {
    .ClampOutputSamples=ENABLE, .OutputSamplesType=DCMIPP_CLAMP_YUV,
    /* BT.601 limited range; hardware matrix rows are Cr, Y, Cb. */
    .RR=112, .RG=-94, .RB=-18, .RA=128,
    .GR=66, .GG=129, .GB=25, .GA=16,
    .BR=-38, .BG=-74, .BB=112, .BA=128
  };
#define CHECK(call) do { if ((call)!=HAL_OK) return -1; } while (0)
  CHECK(HAL_DCMIPP_PIPE_CSI_EnableShare(&hdcmipp, DCMIPP_PIPE2));
#if CAMERA_USE_IMX219
  /* IMX219 Raspberry Pi tuning: 4096 on a 16-bit scale = 16 in RAW8.
   * Remove the pedestal before ISP gain and post-demosaic AE metering.
   * Otherwise x4 turns black into 64. */
  camera_awb.red_q7=camera_awb.blue_q7=128U;
  const DCMIPP_BlackLevelConfTypeDef black = {
    .RedCompBlackLevel=16U, .GreenCompBlackLevel=16U, .BlueCompBlackLevel=16U
  };
  CHECK(HAL_DCMIPP_PIPE_SetISPBlackLevelCalibrationConfig(&hdcmipp, DCMIPP_PIPE1, &black));
  CHECK(HAL_DCMIPP_PIPE_EnableISPBlackLevelCalibration(&hdcmipp, DCMIPP_PIPE1));
#endif
  /* RM0486 P1EXCR1/2 : gain = (multiplicateur / 128) * 2^shift.
   * Gains initiaux neutres avant la première mesure. */
  const DCMIPP_ExposureConfTypeDef exposure = {
    .MultiplierRed = 128U,   .ShiftRed = CAMERA_ISP_GAIN_SHIFT,
    .MultiplierGreen = 128U, .ShiftGreen = CAMERA_ISP_GAIN_SHIFT,
    .MultiplierBlue = 128U,  .ShiftBlue = CAMERA_ISP_GAIN_SHIFT
  };
  CHECK(HAL_DCMIPP_PIPE_SetISPExposureConfig(&hdcmipp, DCMIPP_PIPE1, &exposure));
  CHECK(HAL_DCMIPP_PIPE_EnableISPExposure(&hdcmipp, DCMIPP_PIPE1));
#if CAMERA_USE_IMX219
  bayer.RawBayerType=DCMIPP_RAWBAYER_RGGB;
#else
  bayer.RawBayerType=DCMIPP_RAWBAYER_BGGR;
#endif
  CHECK(HAL_DCMIPP_PIPE_SetISPRawBayer2RGBConfig(&hdcmipp, DCMIPP_PIPE1, &bayer));
  CHECK(HAL_DCMIPP_PIPE_EnableISPRawBayer2RGB(&hdcmipp, DCMIPP_PIPE1));
  /* RGB888 packer stores B first by default. Neural-ART expects R,G,B. */
  CHECK(HAL_DCMIPP_PIPE_EnableRedBlueSwap(&hdcmipp, DCMIPP_PIPE2));
#if CAMERA_SENSOR_FPS == 60U
  /* Recadrage PIPE2 uniquement, après le dématriçage partagé. */
  const DCMIPP_CropConfTypeDef crop = {
    .HStart=(CAMERA_SENSOR_WIDTH-CAMERA_SENSOR_HEIGHT)/2U, .VStart=0U,
    .HSize=CAMERA_SENSOR_HEIGHT, .VSize=CAMERA_SENSOR_HEIGHT,
    .PipeArea=DCMIPP_POSITIVE_AREA
  };
  CHECK(HAL_DCMIPP_PIPE_SetCropConfig(&hdcmipp, DCMIPP_PIPE2, &crop));
  CHECK(HAL_DCMIPP_PIPE_EnableCrop(&hdcmipp, DCMIPP_PIPE2));
#if CAMERA_USE_IMX219
  /* Match the YOLO crop in sensor coordinates, before PIPE2 resizing. */
  const DCMIPP_StatisticExtractionAreaConfTypeDef area = {
    .HStart=crop.HStart, .VStart=crop.VStart, .HSize=crop.HSize, .VSize=crop.VSize
  };
  static const uint32_t sources[3]={DCMIPP_STAT_EXT_SOURCE_POST_DEMOS_R,
    DCMIPP_STAT_EXT_SOURCE_POST_DEMOS_G, DCMIPP_STAT_EXT_SOURCE_POST_DEMOS_B};
  DCMIPP_StatisticExtractionConfTypeDef meter = {
    .Mode=DCMIPP_STAT_EXT_MODE_AVERAGE,
    .Bins=DCMIPP_STAT_EXT_BINS_MODE_LOWER_BINS /* BINS=0: include all pixels */
  };
  CHECK(HAL_DCMIPP_PIPE_SetISPAreaStatisticExtractionConfig(&hdcmipp, DCMIPP_PIPE1, &area));
  CHECK(HAL_DCMIPP_PIPE_EnableISPAreaStatisticExtraction(&hdcmipp, DCMIPP_PIPE1));
  for (uint8_t i=0; i<3; ++i) {
    meter.Source=sources[i];
    CHECK(HAL_DCMIPP_PIPE_SetISPStatisticExtractionConfig(&hdcmipp, DCMIPP_PIPE1,
                                                         DCMIPP_STATEXT_MODULE1+i, &meter));
    CHECK(HAL_DCMIPP_PIPE_EnableISPStatisticExtraction(&hdcmipp, DCMIPP_PIPE1, DCMIPP_STATEXT_MODULE1+i));
  }
#endif
  ds=resize_config(crop.HSize,crop.VSize,CAMERA_AI_WIDTH,CAMERA_AI_HEIGHT);
#else
  ds=resize_config(CAMERA_SENSOR_WIDTH,CAMERA_SENSOR_HEIGHT,CAMERA_AI_WIDTH,CAMERA_AI_ACTIVE_HEIGHT);
#endif
  CHECK(HAL_DCMIPP_PIPE_SetDownsizeConfig(&hdcmipp, DCMIPP_PIPE2, &ds));
  CHECK(HAL_DCMIPP_PIPE_EnableDownsize(&hdcmipp, DCMIPP_PIPE2));
  CHECK(HAL_DCMIPP_PIPE_EnableGammaConversion(&hdcmipp, DCMIPP_PIPE2));
#if CAMERA_ENABLE_USB
  ds=resize_config(CAMERA_SENSOR_WIDTH,CAMERA_SENSOR_HEIGHT,CAMERA_WIDTH,CAMERA_ACTIVE_HEIGHT);
  CHECK(HAL_DCMIPP_PIPE_SetDownsizeConfig(&hdcmipp, DCMIPP_PIPE1, &ds));
  CHECK(HAL_DCMIPP_PIPE_EnableDownsize(&hdcmipp, DCMIPP_PIPE1));
  CHECK(HAL_DCMIPP_PIPE_EnableGammaConversion(&hdcmipp, DCMIPP_PIPE1));
  CHECK(HAL_DCMIPP_PIPE_SetYUVConversionConfig(&hdcmipp, DCMIPP_PIPE1, &yuv));
  CHECK(HAL_DCMIPP_PIPE_EnableYUVConversion(&hdcmipp, DCMIPP_PIPE1));
#else
  (void)yuv;
#endif
  return 0;
#undef CHECK
}

HAL_StatusTypeDef Camera_DCMIPP_StartRGB(uint8_t *a, uint8_t *b)
{
  /* PIPE2 borrows the ISP even when PIPE1 is not writing any YUV data. */
  SET_BIT(hdcmipp.Instance->P1FSCR, DCMIPP_P1FSCR_PIPEN);
  return HAL_DCMIPP_CSI_PIPE_DoubleBufferStart(&hdcmipp, DCMIPP_PIPE2,
      DCMIPP_VIRTUAL_CHANNEL0, (uint32_t)a, (uint32_t)b, DCMIPP_MODE_CONTINUOUS);
}

HAL_StatusTypeDef Camera_DCMIPP_SnapshotUSB(uint8_t *yuy2)
{
  return HAL_DCMIPP_CSI_PIPE_Start(&hdcmipp, DCMIPP_PIPE1,
      DCMIPP_VIRTUAL_CHANNEL0, (uint32_t)yuy2, DCMIPP_MODE_SNAPSHOT);
}

HAL_StatusTypeDef Camera_DCMIPP_Stop(void)
{
  /* Fatal capture cleanup only, foreground context (HAL may wait). */
  HAL_StatusTypeDef status=HAL_DCMIPP_CSI_PIPE_Stop(&hdcmipp, DCMIPP_PIPE2, DCMIPP_VIRTUAL_CHANNEL0);
#if CAMERA_ENABLE_USB
  if (HAL_DCMIPP_CSI_PIPE_Stop(&hdcmipp, DCMIPP_PIPE1, DCMIPP_VIRTUAL_CHANNEL0)!=HAL_OK) status=HAL_ERROR;
#endif
  return status;
}

void Camera_DCMIPP_TraceIRQ(void)
{ if (!camera_diag.frozen) camera_diag.dcmipp_irqs++; }

void HAL_DCMIPP_PIPE_FrameEventCallback(DCMIPP_HandleTypeDef *h, uint32_t pipe)
{
  if (h!=&hdcmipp) return;
  if (pipe==DCMIPP_PIPE2) Profile_Capture(webcam_diag.frames_captured+1U);
  Camera_CSI_FrameReady(pipe);
}

void HAL_DCMIPP_CSI_EndOfFrameEventCallback(DCMIPP_HandleTypeDef *h, uint32_t vc)
{ if (h==&hdcmipp && vc==DCMIPP_VIRTUAL_CHANNEL0) Camera_CSI_Blanking(); }

void HAL_DCMIPP_PIPE_ErrorCallback(DCMIPP_HandleTypeDef *h, uint32_t pipe)
{
  (void)pipe;
  if (h!=&hdcmipp) return;
  webcam_diag.dcmipp_error=h->ErrorCode; webcam_diag.camera_errors++;
  Camera_CSI_CaptureError();
}
void HAL_DCMIPP_ErrorCallback(DCMIPP_HandleTypeDef *h)
{ HAL_DCMIPP_PIPE_ErrorCallback(h, 0); }
