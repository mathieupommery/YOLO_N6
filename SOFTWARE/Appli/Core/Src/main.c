/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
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
/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include "cacheaxi.h"
#include "csi.h"
#include "dcmipp.h"
#include "hpdma.h"
#include "i2c.h"
#include "tim.h"
#include "usb_otg.h"
#include "app_usbx.h"
#include "gpio.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "../../../boot_led.h"
#include "camera_app.h"
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/

/* USER CODE BEGIN PV */
volatile MainProfile main_profile;
typedef struct { uint32_t n, sum, min, max; } CycleStats;
static CycleStats tasks[PROFILE_COUNT];
static volatile uint32_t irq_cycles;
static uint32_t window_tick, window_cycle, window_irq;
static uint32_t wait_cycles;
static uint32_t sleep_us, sleep_count, wall_div, timer_active;
/* One writer in the PIPE2 IRQ. The foreground publishes completion by
 * storing the sequence last. No I2C or division in the callback. */
static volatile uint32_t result_seq, result_cycle;
static uint32_t capture_seq, capture_cycle;
typedef struct { CycleStats period, latency, slack; uint32_t missed; } FrameStats;
static FrameStats frames;

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
static void MPU_Config(void);
/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
/* CubeMX owns clock selection and TIM2 configuration. With the optional
 * 1 MHz counter, timestamps remain valid while the M55 clock is stopped. */
static void App_SleepInit(void)
{
  CLEAR_BIT(SCB->SCR,SCB_SCR_SLEEPDEEP_Msk | SCB_SCR_SLEEPONEXIT_Msk);
  SET_BIT(SCB->SCR,SCB_SCR_SEVONPEND_Msk);
  __HAL_RCC_AXISRAM1_MEM_CLK_SLEEP_ENABLE();
  __HAL_RCC_AXISRAM2_MEM_CLK_SLEEP_ENABLE();
  __HAL_RCC_AXISRAM3_MEM_CLK_SLEEP_ENABLE();
  __HAL_RCC_AXISRAM4_MEM_CLK_SLEEP_ENABLE();
  __HAL_RCC_AXISRAM5_MEM_CLK_SLEEP_ENABLE();
  __HAL_RCC_AXISRAM6_MEM_CLK_SLEEP_ENABLE();
  __HAL_RCC_FLEXRAM_MEM_CLK_SLEEP_ENABLE();
  __HAL_RCC_CACHEAXIRAM_MEM_CLK_SLEEP_ENABLE();
  __HAL_RCC_CACHEAXI_CLK_SLEEP_ENABLE();
  __HAL_RCC_NPU_CLK_SLEEP_ENABLE();
  /* The NPU fetches weights from XSPI2 while the Cortex-M55 waits in WFE. */
  __HAL_RCC_XSPI2_CLK_SLEEP_ENABLE();
  __HAL_RCC_XSPIM_CLK_SLEEP_ENABLE();
  __HAL_RCC_HPDMA1_CLK_SLEEP_ENABLE();
  __HAL_RCC_CSI_CLK_SLEEP_ENABLE();
  __HAL_RCC_DCMIPP_CLK_SLEEP_ENABLE();
#if CAMERA_ENABLE_USB
  __HAL_RCC_USB1_OTG_HS_CLK_SLEEP_ENABLE();
  __HAL_RCC_USB1_OTG_HS_PHY_CLK_SLEEP_ENABLE();
#endif
  wall_div=SystemCoreClock/1000000U;
  if (__HAL_RCC_TIM2_IS_CLK_ENABLED() && TIM2->PSC==399U && TIM2->ARR==UINT32_MAX) {
    __HAL_RCC_TIM2_CLK_SLEEP_ENABLE();
    SET_BIT(TIM2->CR1,TIM_CR1_CEN);
    timer_active=1;
  }
  main_profile.tim2_active=timer_active;
  main_profile.sleep_enabled=1;
}

uint32_t Profile_WallClock(void)
{
  /* Return cycle-equivalent units for the existing profiling interface.
   * Without TIM2 the fallback resolution is one HAL tick. */
  return timer_active ? TIM2->CNT*wall_div : HAL_GetTick()*(wall_div*1000U);
}

static void App_Idle(void)
{
  if (!main_profile.sleep_enabled) return;
  /* SEVONPEND records every IRQ, including NPU0 owned by Neural-ART.
   * Never clear the event between servicing work and WFE. PRIMASK delays
   * dispatch only until the timestamp is read, keeping ISRs out of sleep_us. */
  __disable_irq();
  uint32_t start=timer_active ? TIM2->CNT : 0U;
  __DSB();
  __WFE();
  uint32_t dt=timer_active ? TIM2->CNT-start : 0U;
  __enable_irq();
  if (dt>1U) { sleep_us+=dt; ++sleep_count; }
}

static void add_cycles(CycleStats *s, uint32_t dt)
{
  if (!s->n || dt<s->min) s->min=dt;
  if (dt>s->max) s->max=dt;
  ++s->n;
  s->sum+=dt;
}

/* Subtract the instrumented interrupts, including nested interrupts once. */
uint32_t Profile_CPUClock(void)
{
  uint32_t irq, now;
  do { irq=irq_cycles; now=DWT->CYCCNT; } while (irq!=irq_cycles);
  return now-irq;
}

void Profile_IRQEnd(uint32_t start)
{
  uint32_t mask=__get_PRIMASK();
  __disable_irq();
  irq_cycles=DWT->CYCCNT-start;
  __set_PRIMASK(mask);
}

void Profile_Record(ProfileKind kind,uint32_t cycles)
{
  if (main_profile.enabled) add_cycles(&tasks[kind],cycles);
}

void Profile_Capture(uint32_t sequence)
{
  if (!main_profile.enabled) return;
  uint32_t now=Profile_WallClock();
  if (capture_seq) {
    uint32_t period=now-capture_cycle;
    add_cycles(&frames.period,period);
    uint32_t latency=result_cycle-capture_cycle;
    if (result_seq==capture_seq && latency<=period) {
      add_cycles(&frames.latency,latency);
      add_cycles(&frames.slack,period-latency);
    } else {
      ++frames.missed;
      add_cycles(&frames.slack,0);
    }
  }
  capture_seq=sequence;
  capture_cycle=now;
}

void Profile_Result(uint32_t sequence)
{
  result_cycle=Profile_WallClock();
  __DMB();
  result_seq=sequence;
}

static MainTiming timing_us(CycleStats *s)
{
  uint32_t div=SystemCoreClock/1000000U;
  MainTiming t={0};
  if (s->n && div) {
    t.samples=s->n;
    t.total_us=s->sum/div;
    t.avg_us=(s->sum/s->n+div/2U)/div;
    t.max_us=s->max/div;
    t.min_us=s->min/div;
  }
  *s=(CycleStats){0};
  return t;
}

static void Profile_Start(void)
{
  /* Camera_AppStart has already enabled CYCCNT for the DMA timestamps. */
  window_tick=HAL_GetTick();
  window_irq=irq_cycles;
  window_cycle=Profile_WallClock();
  main_profile.cpu_hz=SystemCoreClock;
  main_profile.enabled=(DWT->CTRL & DWT_CTRL_CYCCNTENA_Msk)!=0;
}

static void Profile_Publish(uint32_t tick)
{
  uint32_t mask=__get_PRIMASK();
  __disable_irq();
  uint32_t now=Profile_WallClock(), irq=irq_cycles;
  FrameStats f=frames;
  frames=(FrameStats){0};
  __set_PRIMASK(mask);
  uint32_t elapsed=now-window_cycle;
  main_profile.window_ms=tick-window_tick;
  uint32_t elapsed_us=elapsed/wall_div;
  main_profile.sleep_us=sleep_us;
  main_profile.sleep_count=sleep_count;
  main_profile.sleep_permille=elapsed_us ? (uint64_t)sleep_us*1000U/elapsed_us : 0;
  sleep_us=sleep_count=0;
  main_profile.wait_poll_us=wait_cycles/(SystemCoreClock/1000000U);
  main_profile.wait_poll_permille=elapsed ? (uint64_t)wait_cycles*1000U/elapsed : 0;
  wait_cycles=0;
  main_profile.dma=timing_us(&tasks[PROFILE_DMA]);
  main_profile.irq_permille=elapsed ? (uint64_t)(irq-window_irq)*1000U/elapsed : 0;
  main_profile.slack_permille=f.period.sum ? (uint64_t)f.slack.sum*1000U/f.period.sum : 0;
  main_profile.missed_frames=f.missed;
  main_profile.frame_period=timing_us(&f.period);
  main_profile.capture_to_result=timing_us(&f.latency);
  main_profile.slack=timing_us(&f.slack);
  main_profile.loop=timing_us(&tasks[PROFILE_LOOP]);
  main_profile.exposure=timing_us(&tasks[PROFILE_AE]);
  main_profile.yolo_cpu=timing_us(&tasks[PROFILE_YOLO]);
  main_profile.usb_cpu=timing_us(&tasks[PROFILE_USB]);
  main_profile.render_cpu=timing_us(&tasks[PROFILE_RENDER]);
  main_profile.inference_wall=timing_us(&tasks[PROFILE_INFERENCE]);
  window_tick=tick;
  window_cycle=now;
  window_irq=irq;
  main_profile.windows++;
}

/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */
  SystemCoreClockUpdate(); /* Horloges configurees par le FSBL. */
  /* USER CODE END 1 */

  /* MPU Configuration--------------------------------------------------------*/
  MPU_Config();

  /* Enable the CPU Cache */

  /* Enable I-Cache---------------------------------------------------------*/
  SCB_EnableICache();

  /* Enable D-Cache---------------------------------------------------------*/
  SCB_EnableDCache();

  /* MCU Configuration--------------------------------------------------------*/
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_HPDMA1_Init();
  MX_CACHEAXI_Init();
  MX_I2C3_Init();
  MX_DCMIPP_Init();
  MX_USB1_OTG_HS_PCD_Init();
  MX_USBX_Init();
  MX_TIM2_Init();
  /* USER CODE BEGIN 2 */
  Led_Set(0,1,0);
  App_SleepInit();
  if (Camera_AppStart() != 0) Error_Handler();
  Profile_Start();
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
    uint32_t start=DWT->CYCCNT;
    uint32_t cpu=Profile_CPUClock();
    uint32_t service=tasks[PROFILE_USB].sum+tasks[PROFILE_RENDER].sum;
    int waiting=pipeline_diag.state==AI_APP_WAIT_CAPTURE && webcam_diag.stage==5;
    Camera_AppTask();
    if (waiting && pipeline_diag.state==AI_APP_WAIT_CAPTURE && main_profile.enabled) {
      service=tasks[PROFILE_USB].sum+tasks[PROFILE_RENDER].sum-service;
      wait_cycles+=Profile_CPUClock()-cpu-service;
    }
    Profile_Record(PROFILE_LOOP,DWT->CYCCNT-start);
    uint32_t tick=HAL_GetTick();
    if (tick-window_tick>=1000U) Profile_Publish(tick);
    App_Idle();
  }
  /* USER CODE END 3 */
}

/**
  * @brief Peripherals Common Clock Configuration
  * @retval None
  */
void PeriphCommonClock_Config(void)
{
  RCC_PeriphCLKInitTypeDef PeriphClkInitStruct = {0};

  /** Initializes the peripherals clock
  */
  PeriphClkInitStruct.PeriphClockSelection = RCC_PERIPHCLK_TIM;
  PeriphClkInitStruct.TIMPresSelection = RCC_TIMPRES_DIV1;
  if (HAL_RCCEx_PeriphCLKConfig(&PeriphClkInitStruct) != HAL_OK)
  {
    Error_Handler();
  }
}

/* USER CODE BEGIN 4 */
/* Autonomous fault indication. Keep IRQs masked and use SysTick in polling
 * only after fatal failure, so this also works from a fault handler. */
static unsigned App_ErrorPulses(void)
{
  const uint32_t e = webcam_diag.error;
  if (__get_IPSR() != 0U) return 7;                  /* CPU exception / IRQ */
  if (e == 23U) return 1;                            /* Model header / checksum */
  if (e >= 2U && e <= 6U) return 2;                  /* Sensor I2C / start */
  if (e == 7U || e == 9U || e == 20U || webcam_diag.camera_errors ||
      webcam_diag.dcmipp_error) return 3;            /* CSI / DCMIPP */
  if (e == 25U || webcam_diag.dma_error) return 6;   /* HPDMA */
  if (e == 10U || e == 24U || webcam_diag.usb_errors) return 5; /* USB */
  if (pipeline_diag.model_status < 0) return 4;       /* Inference */
  return 8;                                          /* Other initialization */
}

static void App_ErrorDelay(uint32_t ms)
{
  while (ms--) {
    while ((SysTick->CTRL & SysTick_CTRL_COUNTFLAG_Msk) == 0U) {}
  }
}

/* USER CODE END 4 */

 /* MPU Configuration */

void MPU_Config(void)
{
  MPU_Region_InitTypeDef MPU_InitStruct = {0};
  MPU_Attributes_InitTypeDef MPU_AttributesInit = {0};
  uint32_t primask_bit = __get_PRIMASK();
  __disable_irq();

  /* Disables the MPU */
  HAL_MPU_Disable();

  /** Initializes and configures the Region 0 and the memory to be protected
  */
  MPU_InitStruct.Enable = MPU_REGION_ENABLE;
  MPU_InitStruct.Number = MPU_REGION_NUMBER0;
  MPU_InitStruct.BaseAddress = 0x34064000;
  MPU_InitStruct.LimitAddress = 0x340AFFFF;
  MPU_InitStruct.AttributesIndex = MPU_ATTRIBUTES_NUMBER1;
  MPU_InitStruct.AccessPermission = MPU_REGION_PRIV_RW;
  MPU_InitStruct.DisableExec = MPU_INSTRUCTION_ACCESS_DISABLE;
  MPU_InitStruct.DisablePrivExec = MPU_PRIV_INSTRUCTION_ACCESS_DISABLE;
  MPU_InitStruct.IsShareable = MPU_ACCESS_NOT_SHAREABLE;

  HAL_MPU_ConfigRegion(&MPU_InitStruct);

  /** Initializes and configures the Region 1 and the memory to be protected
  */
  MPU_InitStruct.Number = MPU_REGION_NUMBER1;
  MPU_InitStruct.BaseAddress = 0x340B0000;
  MPU_InitStruct.LimitAddress = 0x340FFFFF;
  MPU_InitStruct.AttributesIndex = MPU_ATTRIBUTES_NUMBER0;

  HAL_MPU_ConfigRegion(&MPU_InitStruct);

  /** Initializes and configures the Region 2 and the memory to be protected
  */
  MPU_InitStruct.Number = MPU_REGION_NUMBER2;
  MPU_InitStruct.BaseAddress = 0x34100000;
  MPU_InitStruct.LimitAddress = 0x34177FFF;

  HAL_MPU_ConfigRegion(&MPU_InitStruct);

  /** Initializes and configures the Region 3 and the memory to be protected
  */
  MPU_InitStruct.Number = MPU_REGION_NUMBER3;
  MPU_InitStruct.BaseAddress = 0x34178000;
  MPU_InitStruct.LimitAddress = 0x3417FFFF;
  MPU_InitStruct.AttributesIndex = MPU_ATTRIBUTES_NUMBER1;

  HAL_MPU_ConfigRegion(&MPU_InitStruct);

  /** Initializes and configures the Region 4 and the memory to be protected
  */
  MPU_InitStruct.Number = MPU_REGION_NUMBER4;
  MPU_InitStruct.BaseAddress = 0x34200000;
  MPU_InitStruct.LimitAddress = 0x3434FFFF;
  MPU_InitStruct.AttributesIndex = MPU_ATTRIBUTES_NUMBER0;

  HAL_MPU_ConfigRegion(&MPU_InitStruct);

  /** Initializes and configures the Region 5 and the memory to be protected
  */
  MPU_InitStruct.Number = MPU_REGION_NUMBER5;
  MPU_InitStruct.BaseAddress = 0x34350000;
  MPU_InitStruct.LimitAddress = 0x343BFFFF;
  MPU_InitStruct.AttributesIndex = MPU_ATTRIBUTES_NUMBER1;

  HAL_MPU_ConfigRegion(&MPU_InitStruct);

  /** Initializes and configures the Region 6 and the memory to be protected
  */
  MPU_InitStruct.Number = MPU_REGION_NUMBER6;
  MPU_InitStruct.BaseAddress = 0x71000000;
  MPU_InitStruct.LimitAddress = 0x717FFFFF;
  MPU_InitStruct.AccessPermission = MPU_REGION_PRIV_RO;

  HAL_MPU_ConfigRegion(&MPU_InitStruct);

  /** Initializes and configures the Attribute 0 and the memory to be protected
  */
  MPU_AttributesInit.Number = MPU_ATTRIBUTES_NUMBER0;
  MPU_AttributesInit.Attributes = INNER_OUTER(MPU_NOT_CACHEABLE);

  HAL_MPU_ConfigMemoryAttributes(&MPU_AttributesInit);

  /** Initializes and configures the Attribute 1 and the memory to be protected
  */
  MPU_AttributesInit.Number = MPU_ATTRIBUTES_NUMBER1;
  MPU_AttributesInit.Attributes = INNER_OUTER(MPU_WRITE_BACK|MPU_NON_TRANSIENT
                              |MPU_RW_ALLOCATE);

  HAL_MPU_ConfigMemoryAttributes(&MPU_AttributesInit);
  /* Enables the MPU */
  HAL_MPU_Enable(MPU_PRIVILEGED_DEFAULT);

  /* Exit critical section to lock the system and avoid any issue around MPU mechanism */
  __set_PRIMASK(primask_bit);

}

/**
  * @brief  This function is executed in case of error occurrence.
  * @param None
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  __disable_irq();
  const unsigned pulses = App_ErrorPulses();
  Led_Set(1,0,0);
  SysTick->CTRL = 0;
  SysTick->LOAD = SystemCoreClock / 1000U - 1U;
  SysTick->VAL = 0;
  SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk | SysTick_CTRL_ENABLE_Msk;
  for (;;) {
    for (unsigned i=0; i<pulses; ++i) {
      Led_Set(1,0,0);
      App_ErrorDelay(220);
      Led_Set(0,0,0);
      App_ErrorDelay(220);
    }
    App_ErrorDelay(1600);
  }
  /* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
