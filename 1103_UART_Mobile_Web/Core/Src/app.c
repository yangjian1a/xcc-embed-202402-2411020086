#include "app.h"
#include "main.h"
#include "tim.h"
#include "usart.h"
#include "lcd.h"
#include "dht11.h"
#include <stdio.h>
#include <string.h>

/* Same seven-byte calendar layout as the preceding experiment. */
typedef struct { uint8_t year,month,day,week,hour,minute,second; } DateTime;
static volatile DateTime clock_time={26,11,28,6,9,41,33};
static volatile uint8_t dirty=1;
static volatile uint8_t rx_head,rx_tail,rx_overflow,uart_error;
static uint8_t rx_queue[128],rx_byte,packet[7],packet_idx;
static uint32_t last_sample,key_since[3];
static uint8_t key_previous[3]={1,1,1},key_fired[3],sensor_ok,has_sample;
static float temperature,humidity;
#ifndef APP_TEST_DHT_FAIL
#define APP_TEST_DHT_FAIL 0
#endif

static void Send(const char *line)
{
    (void)HAL_UART_Transmit(&huart1,(uint8_t *)line,(uint16_t)strlen(line),30);
}

static uint8_t ValidDate(const DateTime *t)
{
    static const uint8_t days[]={31,28,31,30,31,30,31,31,30,31,30,31};
    uint8_t max_day;
    if(t->year>99 || t->month<1 || t->month>12 || t->week<1 || t->week>7 ||
       t->hour>23 || t->minute>59 || t->second>59) return 0;
    max_day=days[t->month-1];
    if(t->month==2 && t->year%4==0) ++max_day; /* 2000..2099 */
    return t->day>=1 && t->day<=max_day;
}
static DateTime ReadClock(void)
{
    DateTime result;
    uint32_t primask=__get_PRIMASK();
    __disable_irq();
    result.year=clock_time.year; result.month=clock_time.month; result.day=clock_time.day;
    result.week=clock_time.week; result.hour=clock_time.hour;
    result.minute=clock_time.minute; result.second=clock_time.second;
    __set_PRIMASK(primask);
    return result;
}
static void RenderClock(void)
{
    static const char *weeks[]={"","MON","TUE","WED","THU","FRI","SAT","SUN"};
    DateTime t=ReadClock(); char buf[40];
    LCD_SetBackColor(WHITE); LCD_SetTextColor(BLUE);
    sprintf(buf,"20%02u-%02u-%02u %s",t.year,t.month,t.day,weeks[t.week]);
    LCD_ShowString(35,32,(uint8_t *)buf,16);
    LCD_SetBackColor(GREEN); LCD_SetTextColor(RED);
    sprintf(buf,"%02u:%02u:%02u",t.hour,t.minute,t.second);
    LCD_ShowString(70,64,(uint8_t *)buf,32);
}
static void RenderSensor(void)
{
    char buf[40];
    LCD_SetBackColor(BLUE); LCD_SetTextColor(WHITE);
    if(has_sample){ int32_t v=(int32_t)(temperature*10.0f+(temperature>=0?0.5f:-0.5f));
        sprintf(buf,"TEMP: %s%ld.%01ld C     ",v<0?"-":"",(long)(v<0?-v:v)/10,(long)(v<0?-v:v)%10); }
    else strcpy(buf,"TEMP: -- C         ");
    LCD_ShowString(12,126,(uint8_t *)buf,24);
    if(has_sample){ uint32_t v=(uint32_t)(humidity*10.0f+0.5f);
        sprintf(buf,"HUMI: %lu.%01lu %%RH   ",(unsigned long)(v/10U),(unsigned long)(v%10U)); }
    else strcpy(buf,"HUMI: -- %RH       ");
    LCD_ShowString(12,157,(uint8_t *)buf,24);
    LCD_ShowString(12,205,(uint8_t *)(sensor_ok?"DHT11: OK    ":"DHT11: ERROR "),16);
}
static void ProcessByte(uint8_t value)
{
    DateTime next; char line[72];
    /* FF cannot occur in any valid date field. Reset a partial frame immediately. */
    if(value==0xFF){ packet_idx=0; Send("ACK,SYNC\r\n"); return; }
    packet[packet_idx++]=value;
    if(packet_idx<7) return;
    packet_idx=0; memcpy(&next,packet,7);
    Send("ACK,7\r\n");
    if(!ValidDate(&next)){ Send("TIME,ERR,INVALID\r\n"); return; }
    {
        uint32_t mask=__get_PRIMASK(); __disable_irq();
        clock_time.year=next.year; clock_time.month=next.month; clock_time.day=next.day;
        clock_time.week=next.week; clock_time.hour=next.hour;
        clock_time.minute=next.minute; clock_time.second=next.second;
        __HAL_TIM_SET_COUNTER(&htim6,0);
        __HAL_TIM_CLEAR_FLAG(&htim6,TIM_FLAG_UPDATE);
        dirty=1; __set_PRIMASK(mask);
    }
    sprintf(line,"TIME,OK,20%02u-%02u-%02u %02u:%02u:%02u\r\n",
        next.year,next.month,next.day,next.hour,next.minute,next.second);
    Send(line);
}
void App_Init(void)
{
    DHT11_Init(); /* Includes at least two seconds of sensor power-on waiting. */
    LCD_Init(); LCD_Clear(WHITE); LCD_Fill(0,116,320,240,BLUE);
    RenderClock(); RenderSensor();
    last_sample=HAL_GetTick()-2000U;
    (void)HAL_UART_Receive_IT(&huart1,&rx_byte,1);
    (void)HAL_TIM_Base_Start_IT(&htim6);
    (void)HAL_TIM_Base_Start_IT(&htim7);
}
void App_Task(void)
{
    uint32_t now=HAL_GetTick();
    if(rx_overflow || uart_error){
        uint32_t mask=__get_PRIMASK(); __disable_irq();
        rx_tail=rx_head; packet_idx=0; rx_overflow=0; uart_error=0;
        __set_PRIMASK(mask); Send("ERR,UART\r\n");
        if(huart1.RxState==HAL_UART_STATE_READY) (void)HAL_UART_Receive_IT(&huart1,&rx_byte,1);
    }
    while(rx_tail!=rx_head){ uint8_t v=rx_queue[rx_tail]; rx_tail=(uint8_t)((rx_tail+1U)%128U); ProcessByte(v); }
    if(dirty){ uint32_t mask=__get_PRIMASK(); __disable_irq(); dirty=0; __set_PRIMASK(mask); RenderClock(); }
    if((uint32_t)(now-last_sample)>=2000U){
        float t,h; char line[56]; last_sample=now;
        sensor_ok=(uint8_t)(!APP_TEST_DHT_FAIL && DHT11_Read(&t,&h)==0);
        if(sensor_ok){ temperature=t; humidity=h; has_sample=1;
            { int32_t t10=(int32_t)(temperature*10.0f+(temperature>=0?0.5f:-0.5f));
              uint32_t h10=(uint32_t)(humidity*10.0f+0.5f);
              sprintf(line,"ENV,%s%ld.%01ld,%lu.%01lu\r\n",t10<0?"-":"",
                (long)(t10<0?-t10:t10)/10,(long)(t10<0?-t10:t10)%10,
                (unsigned long)(h10/10U),(unsigned long)(h10%10U)); Send(line); }
        }else Send("ERR,DHT11\r\n");
        RenderSensor();
    }
    /* Debounced edges: holding a key never blocks sampling or protocol processing. */
    for(uint8_t i=0;i<3;++i){
        uint8_t level=(uint8_t)HAL_GPIO_ReadPin(GPIOE,(uint16_t)(1U<<i));
        if(level!=key_previous[i]){ key_previous[i]=level; key_since[i]=now; key_fired[i]=0; }
        if(level==GPIO_PIN_RESET && !key_fired[i] && (uint32_t)(now-key_since[i])>=20U){
            uint32_t mask=__get_PRIMASK(); __disable_irq();
            if(i==0) clock_time.hour=(uint8_t)((clock_time.hour+1U)%24U);
            else if(i==1) clock_time.minute=(uint8_t)((clock_time.minute+1U)%60U);
            else clock_time.second=(uint8_t)((clock_time.second+1U)%60U);
            dirty=1; __set_PRIMASK(mask); key_fired[i]=1;
        }
    }
}
void HAL_UART_RxCpltCallback(UART_HandleTypeDef *h)
{
    if(h->Instance==USART1){
        uint8_t next=(uint8_t)((rx_head+1U)%128U);
        if(next!=rx_tail){ rx_queue[rx_head]=rx_byte; rx_head=next; }else rx_overflow=1;
        (void)HAL_UART_Receive_IT(h,&rx_byte,1);
    }
}
void HAL_UART_ErrorCallback(UART_HandleTypeDef *h)
{
    if(h->Instance==USART1){ __HAL_UART_CLEAR_OREFLAG(h); uart_error=1; }
}
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *h)
{
    if(h->Instance==TIM6){
        if(++clock_time.second>=60){ clock_time.second=0;
            if(++clock_time.minute>=60){ clock_time.minute=0;
                if(++clock_time.hour>=24) clock_time.hour=0;
            }
        }
        dirty=1; /* No LCD I/O from timer interrupts. Basic lab intentionally has no date carry. */
    }else if(h->Instance==TIM7){
        static const uint8_t segments[]={0xC0,0xF9,0xA4,0xB0,0x99,0x92,0x82,0xF8,0x80,0x90};
        static uint8_t pos; uint8_t n;
        DateTime t=ReadClock();
        switch(pos){case 0:n=t.hour/10;break;case 1:n=t.hour%10;break;
            case 2:n=t.minute/10;break;case 3:n=t.minute%10;break;
            case 4:n=t.second/10;break;default:n=t.second%10;break;}
        *(volatile uint16_t *)0x68000000UL=(uint16_t)(((uint16_t)(0xFFU^(1U<<pos))<<8)|segments[n]);
        pos=(uint8_t)((pos+1U)%6U);
    }
}
