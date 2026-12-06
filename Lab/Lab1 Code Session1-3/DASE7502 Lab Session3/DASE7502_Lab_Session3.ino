#include <Wire.h>
#include "dht11.h"
#include "LiquidCrystal_I2C.h"

#define DHT11PIN 9

// 创建对象
dht11 DHT11;
LiquidCrystal_I2C lcd(0x27, 16, 2);  // I2C地址，16列2行LCD

void setup()
{
  pinMode(DHT11PIN, OUTPUT);
  lcd.init();
  lcd.backlight();       // 打开LCD背光

  Serial.begin(9600);
  Serial.println("DHT11 + LCD1602 I2C Temperature & Humidity Monitor Started");
  Serial.println("Format: Temperature: xx.xx °C Humidity: xx.xx %");
  Serial.println("-------------------------------------");

  lcd.clear();
}

void loop()
{
  int chk = DHT11.read(DHT11PIN);

  // LCD屏幕输出
  lcd.setCursor(0, 0);
  lcd.print("Temp: ");
  lcd.print((float)DHT11.temperature, 2);
  lcd.print(" C");

  lcd.setCursor(0, 1);
  lcd.print("Hum:  ");
  lcd.print((float)DHT11.humidity, 2);
  lcd.print(" %");

  // 串口监视器输出
  Serial.print("Temperature: ");
  Serial.print((float)DHT11.temperature, 2);
  Serial.print(" °C");
  Serial.print(" Humidity: ");
  Serial.print((float)DHT11.humidity, 2);
  Serial.println(" %");


  delay(2000); // DHT11最少间隔1000ms读取，2000ms安全
}
