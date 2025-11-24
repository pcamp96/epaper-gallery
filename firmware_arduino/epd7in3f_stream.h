#ifndef __EPD_7IN3F_STREAM_H__
#define __EPD_7IN3F_STREAM_H__

#include <Arduino.h>
#include <SPI.h>
#include <WiFiS3.h> // For WiFiClient

// Display resolution
#define EPD_WIDTH 800
#define EPD_HEIGHT 480

/**********************************
Color Index
**********************************/
#define EPD_7IN3F_BLACK 0x0
#define EPD_7IN3F_WHITE 0x1
#define EPD_7IN3F_GREEN 0x2
#define EPD_7IN3F_BLUE 0x3
#define EPD_7IN3F_RED 0x4
#define EPD_7IN3F_YELLOW 0x5
#define EPD_7IN3F_ORANGE 0x6
#define EPD_7IN3F_CLEAN 0x7

class EpdStream {
public:
  EpdStream();
  ~EpdStream();
  int Init(void);
  void Reset(void);
  void DisplayFromStream(WiFiClient &client, long length);
  void DisplayFromProgmem(const uint8_t *image_data);
  void SendCommand(unsigned char command);
  void SendData(unsigned char data);
  void Sleep(void);
  void Clear(unsigned char color);

private:
  unsigned int reset_pin;
  unsigned int dc_pin;
  unsigned int cs_pin;
  unsigned int busy_pin;
  unsigned long width;
  unsigned long height;

  void BusyHigh(void);
  void TurnOnDisplay(void);
  void SpiTransfer(unsigned char data);
};

#endif
