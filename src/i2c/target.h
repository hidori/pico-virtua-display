// I2C target (slave) that receives what the host sends to the display

#pragma once

#include <stdint.h>

// Start receiving at the address, on the default I2C pins of the board
void setupI2cTarget(uint8_t address);

// Change the address
void setI2cTargetAddress(uint8_t address);

// Take the next byte received. isFirst: whether it is the first byte after the address. Returns false if there is none
bool readI2cTarget(uint8_t *byte, bool *isFirst);

// Set the byte sent when the host reads from the display
void setI2cTargetStatus(uint8_t status);
