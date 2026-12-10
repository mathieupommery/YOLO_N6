#ifndef WEBCAM_APP_H
#define WEBCAM_APP_H
#include "webcam_config.h"
#include "main.h"
typedef void (*WebcamGeneratedInit)(void);
__attribute__((noreturn)) void Webcam_AppRun(WebcamGeneratedInit clocks,
    WebcamGeneratedInit gpio, WebcamGeneratedInit i2c,
    WebcamGeneratedInit dcmipp, WebcamGeneratedInit usb);
void Webcam_USBPhyPrepare(void);
extern volatile uint32_t webcam_startup_stage;
#endif
