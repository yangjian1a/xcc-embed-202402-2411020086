#include "dht11.h"

// ?????(84MHz?????)
static void DHT11_Delay_us(uint32_t us)
{
    uint32_t cnt = us * 21;
    while(cnt--);
}

// ??????
static void Pin_Out(void)
{
    GPIO_InitTypeDef gpio = {0};
    gpio.Pin   = DHT11_PIN;
    gpio.Mode  = GPIO_MODE_OUTPUT_PP;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(DHT11_PORT, &gpio);
}

// ????????
static void Pin_In(void)
{
    GPIO_InitTypeDef gpio = {0};
    gpio.Pin  = DHT11_PIN;
    gpio.Mode = GPIO_MODE_INPUT;
    gpio.Pull = GPIO_PULLUP;
    HAL_GPIO_Init(DHT11_PORT, &gpio);
}

// ?????
static void DHT11_Reset(void)
{
    Pin_Out();
    HAL_GPIO_WritePin(DHT11_PORT, DHT11_PIN, 0);
    HAL_Delay(20);
    HAL_GPIO_WritePin(DHT11_PORT, DHT11_PIN, 1);
    DHT11_Delay_us(30);
}

// ????
static uint8_t DHT11_Check(void)
{
    uint8_t retry = 0;
    Pin_In();
    while(HAL_GPIO_ReadPin(DHT11_PORT, DHT11_PIN) && retry<100)
        { retry++; DHT11_Delay_us(1); }
    if(retry >= 100) return 1;

    retry = 0;
    while(!HAL_GPIO_ReadPin(DHT11_PORT, DHT11_PIN) && retry<100)
        { retry++; DHT11_Delay_us(1); }
    if(retry >= 100) return 1;
    return 0;
}

// ?1?
static uint8_t Read_Bit(void)
{
    uint8_t retry = 0;
    while(HAL_GPIO_ReadPin(DHT11_PORT, DHT11_PIN) && retry<100)
        { retry++; DHT11_Delay_us(1); }

    retry = 0;
    while(!HAL_GPIO_ReadPin(DHT11_PORT, DHT11_PIN) && retry<100)
        { retry++; DHT11_Delay_us(1); }

    DHT11_Delay_us(40);
    return HAL_GPIO_ReadPin(DHT11_PORT, DHT11_PIN) ? 1 : 0;
}

// ?1??
static uint8_t Read_Byte(void)
{
    uint8_t dat = 0;
    for(uint8_t i=0; i<8; i++)
    {
        dat <<= 1;
        dat |= Read_Bit();
    }
    return dat;
}

/********************************************************
 * ?????
 * ??:0=??,1=??
 ********************************************************/
uint8_t DHT11_Read(float *temp, float *humi)
{
    uint8_t buf[5];
    DHT11_Reset();
    if(DHT11_Check() != 0) return 1;

    for(uint8_t i=0; i<5; i++)
        buf[i] = Read_Byte();

    // ??:?4??? = ?5??
    if( (buf[0]+buf[1]+buf[2]+buf[3]) == buf[4] )
    {
        *humi = buf[0] + buf[1]*0.1f;
        *temp = buf[2] + (buf[3]&0x7F)*0.1f;
        if(buf[3] & 0x80) *temp = -*temp;
        return 0;
    }
    return 1;
}

/********************************************************
 * ???,????2?
 ********************************************************/
void DHT11_Init(void)
{
    __HAL_RCC_GPIOC_CLK_ENABLE();
    Pin_Out();
    HAL_GPIO_WritePin(DHT11_PORT, DHT11_PIN, 1);
    HAL_Delay(2000);
}
