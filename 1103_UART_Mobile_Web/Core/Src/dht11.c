#include "dht11.h"
/* DWT follows the actual 168 MHz CPU clock; no compiler-dependent busy-loop delay. */
static void delay_us(uint32_t us){uint32_t start=DWT->CYCCNT,cycles=us*(SystemCoreClock/1000000U);while((uint32_t)(DWT->CYCCNT-start)<cycles){}}
static uint8_t wait_level(GPIO_PinState level,uint32_t limit)
{
    uint32_t start=DWT->CYCCNT,cycles=limit*(SystemCoreClock/1000000U);
    while(HAL_GPIO_ReadPin(DHT11_PORT,DHT11_PIN)==level)
        if((uint32_t)(DWT->CYCCNT-start)>cycles)return 1;
    return 0;
}
static void pin_out(void){GPIO_InitTypeDef p={0};p.Pin=DHT11_PIN;p.Mode=GPIO_MODE_OUTPUT_OD;p.Pull=GPIO_PULLUP;p.Speed=GPIO_SPEED_FREQ_HIGH;HAL_GPIO_Init(DHT11_PORT,&p);}
static void pin_in(void){GPIO_InitTypeDef p={0};p.Pin=DHT11_PIN;p.Mode=GPIO_MODE_INPUT;p.Pull=GPIO_PULLUP;HAL_GPIO_Init(DHT11_PORT,&p);}
void DHT11_Init(void)
{
    __HAL_RCC_GPIOC_CLK_ENABLE();CoreDebug->DEMCR|=CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT=0;DWT->CTRL|=DWT_CTRL_CYCCNTENA_Msk;
    pin_out();HAL_GPIO_WritePin(DHT11_PORT,DHT11_PIN,GPIO_PIN_SET);HAL_Delay(2000);
}
uint8_t DHT11_Read(float *temp,float *humi)
{
    uint8_t data[5]={0};uint8_t status=1;uint32_t mask;
    pin_out();HAL_GPIO_WritePin(DHT11_PORT,DHT11_PIN,GPIO_PIN_RESET);HAL_Delay(20);
    mask=__get_PRIMASK();__disable_irq();
    HAL_GPIO_WritePin(DHT11_PORT,DHT11_PIN,GPIO_PIN_SET);delay_us(25);pin_in();
    if(wait_level(GPIO_PIN_SET,100)||wait_level(GPIO_PIN_RESET,100)||wait_level(GPIO_PIN_SET,100))goto done;
    for(uint8_t i=0;i<40;++i){
        uint32_t start,high;
        if(wait_level(GPIO_PIN_RESET,100))goto done;
        start=DWT->CYCCNT;
        if(wait_level(GPIO_PIN_SET,100))goto done;
        high=(uint32_t)(DWT->CYCCNT-start)/(SystemCoreClock/1000000U);
        data[i/8]=(uint8_t)((data[i/8]<<1)|(high>50U?1U:0U));
    }
    if((uint8_t)(data[0]+data[1]+data[2]+data[3])!=data[4])goto done;
    *humi=data[0]+data[1]*0.1f;*temp=data[2]+(data[3]&0x7FU)*0.1f;
    if(data[3]&0x80U)*temp=-*temp;
    if(*humi<0||*humi>100||*temp<-40||*temp>80)goto done;
    status=0;
done:
    __set_PRIMASK(mask);pin_out();HAL_GPIO_WritePin(DHT11_PORT,DHT11_PIN,GPIO_PIN_SET);return status;
}
