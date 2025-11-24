#include "epd7in3f_stream.h"

// Pin Definitions for Arduino R4 WiFi
#define RST_PIN 8
#define DC_PIN 9
#define CS_PIN 10
#define BUSY_PIN 7

EpdStream::EpdStream() {
  reset_pin = RST_PIN;
  dc_pin = DC_PIN;
  cs_pin = CS_PIN;
  busy_pin = BUSY_PIN;
  width = EPD_WIDTH;
  height = EPD_HEIGHT;
}

EpdStream::~EpdStream() {}

void EpdStream::SpiTransfer(unsigned char data) { SPI.transfer(data); }

int EpdStream::Init(void) {
  // Initialize Pins
  pinMode(reset_pin, OUTPUT);
  pinMode(dc_pin, OUTPUT);
  pinMode(cs_pin, OUTPUT);
  pinMode(busy_pin, INPUT);

  SPI.begin();
  SPI.beginTransaction(SPISettings(2000000, MSBFIRST, SPI_MODE0));

  if (digitalRead(busy_pin) == LOW) {
    // It's busy? Wait?
  }

  Reset();
  delay(20);
  BusyHigh();

  // Initialization Sequence (From Waveshare epd7in3f.cpp)
  SendCommand(0xAA); // CMDH
  SendData(0x49);
  SendData(0x55);
  SendData(0x20);
  SendData(0x08);
  SendData(0x09);
  SendData(0x18);

  SendCommand(0x01);
  SendData(0x3F);
  SendData(0x00);
  SendData(0x32);
  SendData(0x2A);
  SendData(0x0E);
  SendData(0x2A);

  SendCommand(0x00);
  SendData(0x5F);
  SendData(0x69);

  SendCommand(0x03);
  SendData(0x00);
  SendData(0x54);
  SendData(0x00);
  SendData(0x44);

  SendCommand(0x05);
  SendData(0x40);
  SendData(0x1F);
  SendData(0x1F);
  SendData(0x2C);

  SendCommand(0x06);
  SendData(0x6F);
  SendData(0x1F);
  SendData(0x1F);
  SendData(0x22);

  SendCommand(0x08);
  SendData(0x6F);
  SendData(0x1F);
  SendData(0x1F);
  SendData(0x22);

  SendCommand(0x13); // IPC
  SendData(0x00);
  SendData(0x04);

  SendCommand(0x30);
  SendData(0x3C);

  SendCommand(0x41); // TSE
  SendData(0x00);

  SendCommand(0x50);
  SendData(0x3F);

  SendCommand(0x60);
  SendData(0x02);
  SendData(0x00);

  SendCommand(0x61);
  SendData(0x03);
  SendData(0x20);
  SendData(0x01);
  SendData(0xE0);

  SendCommand(0x82);
  SendData(0x1E);

  SendCommand(0x84);
  SendData(0x00);

  SendCommand(0x86); // AGID
  SendData(0x00);

  SendCommand(0xE3);
  SendData(0x2F);

  SendCommand(0xE0); // CCSET
  SendData(0x00);

  SendCommand(0xE6); // TSSET
  SendData(0x00);

  return 0;
}

void EpdStream::SendCommand(unsigned char command) {
  digitalWrite(dc_pin, LOW);
  digitalWrite(cs_pin, LOW);
  SpiTransfer(command);
  digitalWrite(cs_pin, HIGH);
}

void EpdStream::SendData(unsigned char data) {
  digitalWrite(dc_pin, HIGH);
  digitalWrite(cs_pin, LOW);
  SpiTransfer(data);
  digitalWrite(cs_pin, HIGH);
}

void EpdStream::BusyHigh(void) {
  // If BUSY=0 then waiting (Active Low)
  while (!digitalRead(busy_pin)) {
    delay(1);
  }
}

void EpdStream::Reset(void) {
  digitalWrite(reset_pin, HIGH);
  delay(20);
  digitalWrite(reset_pin, LOW);
  delay(2);
  digitalWrite(reset_pin, HIGH);
  delay(20);
}

void EpdStream::TurnOnDisplay(void) {
  SendCommand(0x04); // POWER_ON
  BusyHigh();

  SendCommand(0x12); // DISPLAY_REFRESH
  SendData(0x00);
  BusyHigh();

  SendCommand(0x02); // POWER_OFF
  SendData(0x00);
  BusyHigh();
}

void EpdStream::DisplayFromStream(WiFiClient &client, long length) {
  unsigned long i, j;
  unsigned long count = 0;

  // Expected size: 800 * 480 / 2 = 192000 bytes (4 bits per pixel)
  // Or is it? The 7-color display uses 4 bits per pixel packed?
  // The original code loops:
  // for(i=0; i<height; i++) {
  //    for(j=0; j<width/2; j++) {
  //        SendData(image[j + width*i]);
  //    }
  // }
  // Wait, width*i index implies width is the stride.
  // But the inner loop goes to width/2.
  // If image is UBYTE array, index j + width*i accesses bytes.
  // So if width=800, stride is 800 bytes?
  // But inner loop only sends 400 bytes per row?
  // That would mean only half the data is sent, or the image array is packed 2
  // pixels/byte but sized as 1 pixel/byte? Let's look at the original code
  // again: SendData(image[j + width*i]); If width=800, row 0 reads 0..399. Row
  // 1 reads 800..1199. So bytes 400..799 are skipped? This implies the input
  // buffer in the original code was maybe full width but only half used? OR,
  // `width` in the loop condition `j<width/2` refers to the loop counter, but
  // `width` in index `width*i` refers to the image width.

  // Let's assume the server sends a PACKED image (2 pixels per byte, 4 bits
  // each). So the server sends 800/2 = 400 bytes per row. Total bytes = 400 *
  // 480 = 192,000 bytes.

  SendCommand(0x10); // Data Start Transmission

  unsigned long expected_bytes = (width / 2) * height;

  // We just read exactly expected_bytes from the stream and send them.
  // We don't need to worry about the weird indexing if the stream is already
  // packed correctly. The Python script generates a PIL image. PIL 'P' mode is
  // 1 byte per pixel. We need to ensure the Python script packs it to 4-bit!
  // Wait, the Python script currently saves as PNG.
  // The Arduino cannot decode PNG!
  // We need the server to serve RAW binary data (or a simple bitmap).
  // The implementation plan missed this! The R4 cannot decode PNG easily.
  // I need to update the Python script to output a .bin file (raw bytes).

  // Assuming for now the stream provides raw bytes:

  uint8_t buff[128];
  while (count < expected_bytes && client.connected()) {
    int available = client.available();
    if (available > 0) {
      int to_read = min(available, (int)sizeof(buff));
      int read_count = client.read(buff, to_read);
      for (int k = 0; k < read_count; k++) {
        SendData(buff[k]);
        count++;
        if (count >= expected_bytes)
          break;
      }
      if (count % 10000 == 0) {
        Serial.print("Sent: ");
        Serial.println(count);
      }
    }
  }
  Serial.print("Total bytes sent: ");
  Serial.println(count);
  Serial.print("Expected bytes: ");
  Serial.println(expected_bytes);

  TurnOnDisplay();
}

void EpdStream::DisplayFromProgmem(const uint8_t *image_data) {
  unsigned long width_bytes =
      (EPD_WIDTH % 8 == 0) ? (EPD_WIDTH / 2) : (EPD_WIDTH / 2 + 1);
  unsigned long height = EPD_HEIGHT;
  unsigned long expected_bytes = width_bytes * height;
  unsigned long count = 0;
  unsigned long idx = 0;

  SendCommand(0x10);

  while (count < expected_bytes) {
    uint8_t flag = pgm_read_byte(&image_data[idx++]);

    if (flag >= 128) {
      // Repeat run
      int run_len = (flag - 128) + 2;
      uint8_t val = pgm_read_byte(&image_data[idx++]);
      for (int i = 0; i < run_len; i++) {
        SendData(val);
        count++;
        if (count >= expected_bytes)
          break;
      }
    } else {
      // Literal run
      int run_len = flag + 1;
      for (int i = 0; i < run_len; i++) {
        uint8_t val = pgm_read_byte(&image_data[idx++]);
        SendData(val);
        count++;
        if (count >= expected_bytes)
          break;
      }
    }
  }
  TurnOnDisplay();
}

void EpdStream::Sleep(void) {
  SendCommand(0x07); // DEEP_SLEEP
  SendData(0xA5);
}

void EpdStream::Clear(unsigned char color) {
  unsigned long i, j;
  SendCommand(0x10);
  for (i = 0; i < height; i++) {
    for (j = 0; j < width / 2; j++) {
      SendData((color << 4) | color);
    }
  }
  TurnOnDisplay();
}
