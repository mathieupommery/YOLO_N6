#ifndef OV5647_I2C_H
#define OV5647_I2C_H
/* GPIO/I2C are initialized by CubeMX; these calls program the sensor only. */
int OV5647_I2C_Init(void);
int OV5647_I2C_Start(void);
#endif
