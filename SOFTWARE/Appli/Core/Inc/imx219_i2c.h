#ifndef IMX219_I2C_H
#define IMX219_I2C_H
#include <stdint.h>
typedef struct {
  uint32_t enabled, target; /* Live Expressions: 0 freezes the last settings. */
  uint32_t luma, lines, exposure_us, gain_code, gain_x100;
  uint32_t updates, errors, last_error, limit;
} IMX219Exposure;
extern volatile IMX219Exposure imx_ae;
void IMX219_AutoExposure(uint32_t luma);
void IMX219_I2C_Prepare(void);
int IMX219_I2C_Init(void);
int IMX219_I2C_Start(void);
#endif
