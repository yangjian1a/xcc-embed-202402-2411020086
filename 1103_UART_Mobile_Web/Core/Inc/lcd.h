#ifndef LCD_H
#define LCD_H
#include "main.h"
#define WHITE 0xFFFF
#define BLUE 0x001F
#define GREEN 0x07E0
#define RED 0xF800
void LCD_Init(void);
void LCD_Clear(uint16_t color);
void LCD_Fill(uint16_t x0,uint16_t y0,uint16_t x1,uint16_t y1,uint16_t color);
void LCD_SetBackColor(uint16_t color);
void LCD_SetTextColor(uint16_t color);
void LCD_ShowString(uint16_t x,uint16_t y,uint8_t *text,uint8_t size);
#endif
