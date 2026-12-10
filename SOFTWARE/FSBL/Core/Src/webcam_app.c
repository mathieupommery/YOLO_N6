#include "webcam_app.h"
#include "camera_webcam.h"
#include "app_usbx.h"

#if !defined(HAL_DCMIPP_MODULE_ENABLED) || !defined(HAL_I2C_MODULE_ENABLED) || !defined(HAL_PCD_MODULE_ENABLED)
#error "Enable DCMIPP, I2C3 and USB1 Device HS in the FSBL CubeMX context."
#endif
#if !defined(UX_STANDALONE)
#error "This webcam application requires USBX standalone mode."
#endif
_Static_assert(WEBCAM_WIDTH == 320U && WEBCAM_HEIGHT == 240U && WEBCAM_HS_FPS == 15U && WEBCAM_FS_FPS == 4U,
               "Update the UVC byte descriptors and ISP together before changing the video mode.");
extern DCMIPP_HandleTypeDef hdcmipp;
volatile uint32_t webcam_startup_stage;

void Webcam_USBPhyPrepare(void)
{
  /* The generator does not select FSEL for this embedded PHY. This is a
     register supplement to HAL_PCD_MspInit, not a second PCD initialization.
     Register access requires the controller clock before the generated block. */
  __HAL_RCC_USB1_OTG_HS_CLK_ENABLE();
  MODIFY_REG(USB1_HS_PHYC->USBPHYC_CR, USB_USBPHYC_CR_FSEL,
             2U << USB_USBPHYC_CR_FSEL_Pos); /* HSE/2 = 24 MHz */
}

void Webcam_AppRun(WebcamGeneratedInit clocks, WebcamGeneratedInit gpio,
                   WebcamGeneratedInit i2c, WebcamGeneratedInit dcmipp,
                   WebcamGeneratedInit usb)
{
  webcam_startup_stage=1;
  SCB_DisableDCache();
  SCB_EnableICache();
  HAL_Init();
  clocks();                  /* The generated SystemClock_Config, once. */
  webcam_startup_stage=2;
  gpio();
  Webcam_MemorySecurityInit(); /* SRAM shutdown/test and FSBL RIF supplements. */
  i2c();
  dcmipp();
  webcam_startup_stage=3;
  /* Fail visibly if a regenerated IOC no longer matches the validated profile. */
  if (__HAL_RCC_GET_FLAG(RCC_FLAG_HSERDY)==RESET || HSE_VALUE!=48000000U ||
      HAL_RCCEx_GetPeriphCLKFreq(RCC_PERIPHCLK_CSI)!=20000000U ||
      HAL_RCCEx_GetPeriphCLKFreq(RCC_PERIPHCLK_DCMIPP)!=200000000U ||
      HAL_RCCEx_GetPeriphCLKFreq(RCC_PERIPHCLK_I2C3)!=64000000U ||
      (DCMIPP->P1PPCR & DCMIPP_P1PPCR_FORMAT)!=DCMIPP_PIXEL_PACKER_FORMAT_YUV422_1 ||
      DCMIPP->P1PPM0PR!=WEBCAM_WIDTH*2U) {
    webcam_diag.error=13;
    Error_Handler();
  }
  usb();
  if (MX_USBX_Init()!=UX_SUCCESS) {webcam_diag.error=10;Error_Handler();}
  if (Webcam_USBStart()!=0) {webcam_diag.error=11;Error_Handler();}
  Webcam_CameraInit();
  webcam_startup_stage=4;
  for (;;) {
    ux_system_tasks_run();
    Webcam_CameraTask();
    Webcam_VideoTask();
  }
}
