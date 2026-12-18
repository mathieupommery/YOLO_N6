/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.h
  * @brief          : Header for main.c file.
  *                   This file contains the common defines of the application.
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */

/* Define to prevent recursive inclusion -------------------------------------*/
#ifndef __MAIN_H
#define __MAIN_H

#ifdef __cplusplus
extern "C" {
#endif

#if defined ( __ICCARM__ )
#  define CMSE_NS_CALL  __cmse_nonsecure_call
#  define CMSE_NS_ENTRY __cmse_nonsecure_entry
#else
#  define CMSE_NS_CALL  __attribute((cmse_nonsecure_call))
#  define CMSE_NS_ENTRY __attribute((cmse_nonsecure_entry))
#endif

/* Includes ------------------------------------------------------------------*/
#include "stm32n6xx_hal.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */

/* USER CODE END Includes */

/* Exported types ------------------------------------------------------------*/
/* Function pointer declaration in non-secure*/
#if defined ( __ICCARM__ )
typedef void (CMSE_NS_CALL *funcptr)(void);
#else
typedef void CMSE_NS_CALL (*funcptr)(void);
#endif

/* typedef for non-secure callback functions */
typedef funcptr funcptr_NS;

/* USER CODE BEGIN ET */
typedef struct {
  uint32_t samples, avg_us, min_us, max_us, total_us;
} MainTiming;

typedef struct {
  uint32_t enabled, cpu_hz, window_ms, windows;
  uint32_t sleep_enabled, tim2_active, sleep_us, sleep_permille, sleep_count;
  uint32_t missed_frames, slack_permille, irq_permille;
  /* Polling between frames, excluding measured USB, render and IRQ time.
   * Contains housekeeping. This is not a hardware idle counter. */
  uint32_t wait_poll_us, wait_poll_permille;
  MainTiming dma;
  MainTiming frame_period, capture_to_result, slack;
  MainTiming loop, exposure, yolo_cpu, usb_cpu, render_cpu, inference_wall;
} MainProfile;
extern volatile MainProfile main_profile;
typedef enum { PROFILE_LOOP, PROFILE_AE, PROFILE_YOLO, PROFILE_USB,
               PROFILE_RENDER, PROFILE_INFERENCE, PROFILE_DMA, PROFILE_COUNT } ProfileKind;

/* USER CODE END ET */

/* Exported constants --------------------------------------------------------*/
/* USER CODE BEGIN EC */

/* USER CODE END EC */

/* Exported macro ------------------------------------------------------------*/
/* USER CODE BEGIN EM */

/* USER CODE END EM */

/* Exported functions prototypes ---------------------------------------------*/
void Error_Handler(void);

/* USER CODE BEGIN EFP */
uint32_t Profile_WallClock(void);
void App_UsbIRQ(void);
/* Keep the event latched if work becomes ready before the idle instruction. */
static inline void App_Continue(void) { __SEV(); }
uint32_t Profile_CPUClock(void);
void Profile_IRQEnd(uint32_t start);
void Profile_Record(ProfileKind kind, uint32_t cycles);
void Profile_Capture(uint32_t sequence);
void Profile_Result(uint32_t sequence);

/* USER CODE END EFP */

/* Private defines -----------------------------------------------------------*/
#define CAM_IN_Pin GPIO_PIN_14
#define CAM_IN_GPIO_Port GPIOF
#define CAM_OUT_Pin GPIO_PIN_15
#define CAM_OUT_GPIO_Port GPIOF

/* USER CODE BEGIN Private defines */

/* USER CODE END Private defines */

#ifdef __cplusplus
}
#endif

#endif /* __MAIN_H */
