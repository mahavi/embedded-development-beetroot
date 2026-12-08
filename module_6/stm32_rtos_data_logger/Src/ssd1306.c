#include "ssd1306.h"
#include "font5x7.h"

#include <stddef.h>
#include <string.h>

#define SSD1306_I2C_ADDRESS                                                    \
  (0x3CU << 1) /* STM32 HAL uses a shifted address.                            \
                */
#define SSD1306_TIMEOUT_MS 100U
#define SSD1306_WIDTH 128U
#define SSD1306_COMMAND_STREAM 0x00U
#define SSD1306_DATA_STREAM 0x40U

static const uint8_t *glyph_for(char character) {
  unsigned char code = (unsigned char)character;

  if (code >= 'a' && code <= 'z') {
    code = (unsigned char)('A' + code - 'a');
  }
  if (code == '|') {
    return FONT5X7_BAR;
  }
  if (code < FONT5X7_FIRST_CHARACTER || code > FONT5X7_LAST_CHARACTER) {
    code = '?';
  }

  return FONT5X7[code - FONT5X7_FIRST_CHARACTER];
}

HAL_StatusTypeDef ssd1306_write_line(I2C_HandleTypeDef *i2c, uint8_t line,
                                     const char *text) {
  if (i2c == NULL || text == NULL || line >= SSD1306_LINE_COUNT) {
    return HAL_ERROR;
  }

  uint8_t position[] = {
      SSD1306_COMMAND_STREAM,
      (uint8_t)(0xB0U | line), /* Select the eight-pixel page. */
      0x00U, 0x10U             /* Start at column zero. */
  };
  uint8_t pixels[SSD1306_WIDTH + 1U] = {SSD1306_DATA_STREAM};

  for (size_t column = 0; column < SSD1306_LINE_COLUMNS && text[column] != '\0';
       column++) {
    memcpy(&pixels[1U + column * FONT5X7_ADVANCE], glyph_for(text[column]),
           FONT5X7_GLYPH_WIDTH);
  }

  HAL_StatusTypeDef status = HAL_I2C_Master_Transmit(
      i2c, SSD1306_I2C_ADDRESS, position, sizeof(position), SSD1306_TIMEOUT_MS);
  if (status != HAL_OK) {
    return status;
  }

  return HAL_I2C_Master_Transmit(i2c, SSD1306_I2C_ADDRESS, pixels,
                                 sizeof(pixels), SSD1306_TIMEOUT_MS);
}

HAL_StatusTypeDef ssd1306_init(I2C_HandleTypeDef *i2c) {
  if (i2c == NULL) {
    return HAL_ERROR;
  }

  uint8_t setup[] = {
      SSD1306_COMMAND_STREAM,
      0xAEU, /* Display off while configuring. */
      0xD5U,
      0x80U, /* Oscillator frequency and divide ratio. */
      0xA8U,
      0x3FU, /* 64-row multiplex ratio. */
      0xD3U,
      0x00U, /* Display offset. */
      0x40U, /* Display start line zero. */
      0x8DU,
      0x14U, /* Enable the internal charge pump. */
      0x20U,
      0x02U, /* Page addressing mode. */
      0xA1U, /* Segment remap. */
      0xC8U, /* Reverse COM scan direction. */
      0xDAU,
      0x12U, /* COM wiring for a 128x64 panel. */
      0x81U,
      0x7FU, /* Contrast. */
      0xD9U,
      0xF1U, /* Pre-charge period. */
      0xDBU,
      0x30U, /* VCOMH deselect level. */
      0x2EU, /* Deactivate scrolling. */
      0xA4U, /* Display the contents of RAM. */
      0xA6U  /* Normal polarity. */
  };
  HAL_StatusTypeDef status = HAL_I2C_Master_Transmit(
      i2c, SSD1306_I2C_ADDRESS, setup, sizeof(setup), SSD1306_TIMEOUT_MS);
  if (status != HAL_OK) {
    return status;
  }

  for (uint8_t line = 0; line < SSD1306_LINE_COUNT; line++) {
    status = ssd1306_write_line(i2c, line, "");
    if (status != HAL_OK) {
      return status;
    }
  }

  uint8_t display_on[] = {SSD1306_COMMAND_STREAM, 0xAFU};
  return HAL_I2C_Master_Transmit(i2c, SSD1306_I2C_ADDRESS, display_on,
                                 sizeof(display_on), SSD1306_TIMEOUT_MS);
}
