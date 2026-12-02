#ifndef __DHT11_H
#define __DHT11_H
#include "stm32f4xx_hal.h"

#define DHT11_PORT  GPIOC
#define DHT11_PIN   GPIO_PIN_13

void    DHT11_Init(void);
uint8_t DHT11_Read(float *temp, float *humi);

#endif
