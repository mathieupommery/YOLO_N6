#ifndef WEBCAM_CONFIG_H
#define WEBCAM_CONFIG_H
/* Application entry selected from main.c USER CODE 1. This profile stays in FSBL. */
#ifndef WEBCAM_FSBL_APP
#define WEBCAM_FSBL_APP 1
#endif
#define WEBCAM_USB_POOL_BYTES (64U * 1024U)
#define WEBCAM_USB_PACKET_COUNT 8U
#define WEBCAM_USB_HS_MPS 512U
#define WEBCAM_USB_FS_MPS 1023U
#endif
