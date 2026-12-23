/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : extmem_manager.c
  * @version        : 1.0.0
  * @brief          : This file implements the extmem configuration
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
#include "extmem_manager.h"
#include <string.h>

/* USER CODE BEGIN Includes */
#include "memory_wrapper.h"

/* USER CODE END Includes */

/* USER CODE BEGIN PV */
volatile struct {
  uint32_t step, sck, pp, erase;
  int32_t init_rc, map_rc;
  uint32_t first_id, spi_id, sector, sectors_done, hal_error, sr;
  int32_t erase_rc;
} loader_opi;
/* Private variables ---------------------------------------------------------*/

/* USER CODE END PV */

/* USER CODE BEGIN PFP */
/* Private function prototypes -----------------------------------------------*/

/* USER CODE END PFP */

/*
 * -- Insert your variables declaration here --
 */
/* USER CODE BEGIN 0 */
/* CubeProgrammer can re-enter Init with the NOR still in octal DDR.
 * The controller has already been initialized by CubeMX at 25 MHz. */
static uint32_t Loader_SpiId(void)
{
  uint8_t id[3] = {0};
  XSPI_RegularCmdTypeDef cmd = {0};
  cmd.OperationType = HAL_XSPI_OPTYPE_COMMON_CFG;
  cmd.IOSelect = HAL_XSPI_SELECT_IO_7_0;
  cmd.InstructionMode = HAL_XSPI_INSTRUCTION_1_LINE;
  cmd.InstructionWidth = HAL_XSPI_INSTRUCTION_8_BITS;
  cmd.Instruction = 0x9FU;
  cmd.DataMode = HAL_XSPI_DATA_1_LINE;
  cmd.DataLength = sizeof id;
  if (HAL_XSPI_Command(&hxspi2,&cmd,100U) != HAL_OK ||
      HAL_XSPI_Receive(&hxspi2,id,100U) != HAL_OK) {
    loader_opi.hal_error = hxspi2.ErrorCode;
    return 0xffffffffU;
  }
  return ((uint32_t)id[0]<<16) | ((uint32_t)id[1]<<8) | id[2];
}

static int Loader_EnsureSpi(void)
{
  loader_opi.first_id = loader_opi.spi_id = Loader_SpiId();
  if (loader_opi.first_id == 0xc2813bU) return 1;
  if (loader_opi.hal_error) return 0;
  /* Reset enable + reset memory in the previous 8D-8D-8D protocol.
   * Never retry a program/erase or use this during a transfer. */
  XSPI_RegularCmdTypeDef cmd = {0};
  cmd.OperationType = HAL_XSPI_OPTYPE_COMMON_CFG;
  cmd.IOSelect = HAL_XSPI_SELECT_IO_7_0;
  cmd.InstructionMode = HAL_XSPI_INSTRUCTION_8_LINES;
  cmd.InstructionWidth = HAL_XSPI_INSTRUCTION_16_BITS;
  cmd.InstructionDTRMode = HAL_XSPI_INSTRUCTION_DTR_ENABLE;
  cmd.DataMode = HAL_XSPI_DATA_NONE;
  cmd.Instruction = 0x6699U;
  if (HAL_XSPI_Command(&hxspi2,&cmd,100U) != HAL_OK) return 0;
  cmd.Instruction = 0x9966U;
  if (HAL_XSPI_Command(&hxspi2,&cmd,100U) != HAL_OK) return 0;
  HAL_Delay(100U);
  loader_opi.spi_id = Loader_SpiId();
  return loader_opi.spi_id == 0xc2813bU;
}

/* Accept either the last sector base or its last byte, both inclusive. */
MEM_STATUS memory_sectorerase(uint32_t first, uint32_t last, uint32_t size)
{
  const uint32_t base = STM32EXTLOADER_DEVICE_ADDR;
  loader_opi.sectors_done = 0;
  loader_opi.erase_rc = -99;
  if (loader_opi.step != 4 || size != STM32EXTLOADER_DEVICE_SECTOR_SIZE ||
      first < base || last < first || last-base >= STM32EXTLOADER_DEVICE_SIZE)
    return MEM_FAIL;
  first -= first % size;
  last -= last % size;
  for (uint32_t addr=first; addr<=last; addr+=size) {
    loader_opi.sector = addr;
    loader_opi.erase_rc = EXTMEM_EraseSector(EXTMEMORY_1,addr-base,size);
    loader_opi.hal_error = hxspi2.ErrorCode;
    loader_opi.sr = hxspi2.Instance->SR;
    if (loader_opi.erase_rc != EXTMEM_OK) return MEM_FAIL;
    ++loader_opi.sectors_done;
  }
  return MEM_OK;
}

/* Use the generated descriptor and keep the result for the loader API. */
static void Loader_InitOctal(uint32_t id, uint32_t hz)
{
  loader_opi.step = 1;
  loader_opi.init_rc = loader_opi.map_rc = -99;
  if (!Loader_EnsureSpi()) {
    return;
  }
  EXTMEM_DefinitionTypeDef *mem = &extmem_list_config[id];
  EXTMEM_DRIVER_NOR_SFDP_ObjectTypeDef *nor = &mem->NorSfdpObject;
  EXTMEM_DRIVER_NOR_SFDP_InfoTypeDef *info = &nor->sfdp_private.DriverInfo;
  __HAL_RCC_BSEC_CLK_ENABLE();
  if (hz != 200000000U || !(PWR->SVMCR3 & PWR_SVMCR3_VDDIO3VRSEL) ||
      !(BSEC->OTPVLDRx[3] & BSEC->SFSRx[3] & (1UL << 28)) ||
      !(BSEC->FVRw[124] & (1UL << 15))) return;
  /* The debugger/programmer writes SRAM via SWD, outside the M55 D-cache. */
  if (SCB->CCR & SCB_CCR_DC_Msk) SCB_DisableDCache();
  loader_opi.step = 2;
  loader_opi.init_rc = EXTMEM_Init(id,hz);
  if (loader_opi.init_rc != EXTMEM_OK) return;
  loader_opi.step = 3;
  loader_opi.sck = hz / (1U + (hxspi2.Instance->DCR2 & XSPI_DCR2_PRESCALER));
  loader_opi.erase = info->EraseType1Command;
  if (nor->sfdp_private.ManuID != 0xc2 || nor->sfdp_private.FlashSize != 27 ||
      nor->sfdp_private.PageSize != 256 || info->SpiPhyLink != PHY_LINK_8D8D8D ||
      info->ReadInstruction != 0xee || info->EraseType1Size != 12 ||
      info->EraseType1Command != 0x21 || nor->sfdp_private.SALObject.CommandExtension != 1 ||
      loader_opi.sck != hz) return;
  /* MX66UW1G45G OPI page program is 12 ED. SAL adds the complement. */
  info->PageProgramInstruction = 0x12;
  loader_opi.pp = info->PageProgramInstruction;
  loader_opi.step = 4;
}

/* ST's Init() reports failure through this weak hook. Never map a failed init. */
MEM_STATUS memory_mapmode(MEM_MAPSTAT state)
{
  if (loader_opi.step >= 4)
    loader_opi.map_rc = EXTMEM_MemoryMappedMode(EXTMEMORY_1,
                        state == MEM_MAPENABLE ? EXTMEM_ENABLE : EXTMEM_DISABLE);
  if (loader_opi.step < 4 || loader_opi.map_rc != EXTMEM_OK) {
    return MEM_FAIL;
  }
  loader_opi.step = state == MEM_MAPENABLE ? 5 : 4;
  return MEM_OK;
}

/* USER CODE END 0 */

/*
 * -- Insert your external function declaration here --
 */
/* USER CODE BEGIN 1 */

/* USER CODE END 1 */

/**
  * Init External memory manager
  * @retval None
  */
void MX_EXTMEM_MANAGER_Init(void)
{

  /* USER CODE BEGIN MX_EXTMEM_Init_PreTreatment */
  /* Redirect just the generated call below, without initializing twice. */
#define EXTMEM_Init Loader_InitOctal


  /* USER CODE END MX_EXTMEM_Init_PreTreatment */

  /* Initialization of the memory parameters */
  memset(extmem_list_config, 0x0, sizeof(extmem_list_config));

  /* EXTMEMORY_1 */
  extmem_list_config[EXTMEMORY_1].MemType = EXTMEM_NOR_SFDP;
  extmem_list_config[EXTMEMORY_1].Handle = (void*)&hxspi2;
  extmem_list_config[EXTMEMORY_1].ConfigType = EXTMEM_LINK_CONFIG_8LINES;

  EXTMEM_Init(EXTMEMORY_1, HAL_RCCEx_GetPeriphCLKFreq(RCC_PERIPHCLK_XSPI2));

  /* USER CODE BEGIN MX_EXTMEM_Init_PostTreatment */
#undef EXTMEM_Init

  /* USER CODE END MX_EXTMEM_Init_PostTreatment */
}
