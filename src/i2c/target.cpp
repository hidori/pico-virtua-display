// I2C target (see target.h). Wire is not used, because it drops the bytes after the first 256 of a transfer, while
// drivers of displays may send a whole screen (1025 bytes) in one transfer

#include "target.h"

#include <Arduino.h>
#include <hardware/i2c.h>
#include <hardware/irq.h>

// The controller connected to the default I2C pins (GP4 and GP5 on all of the target boards)
static_assert(PIN_WIRE0_SDA == 4 && PIN_WIRE0_SCL == 5, "The I2C controller below is for GP4 and GP5");
static i2c_inst_t *const I2C = i2c0;

// Fast mode, the highest speed of the SSD1306
static const uint32_t SPEED_HZ = 400000;

// Bytes waiting to be read, with FIRST_DATA_BYTE of the register. The size is a power of 2, and enough for about 90 ms
static const uint32_t BUFFER_SIZE = 4096;
static volatile uint16_t buffer[BUFFER_SIZE];
static volatile uint32_t writeCount;
static volatile uint32_t readCount;

static volatile uint8_t statusByte;

static void onInterrupt() {
  i2c_hw_t *hw = i2c_get_hw(I2C);
  while (hw->rxflr > 0) {
    if (writeCount - readCount == BUFFER_SIZE) {
      // Leave the bytes in the hardware, which makes the host wait, until readI2cTarget() makes room
      hw_clear_bits(&hw->intr_mask, I2C_IC_INTR_MASK_M_RX_FULL_BITS);
      break;
    }
    buffer[writeCount % BUFFER_SIZE] = hw->data_cmd;
    writeCount = writeCount + 1;
  }
  if (hw->intr_stat & I2C_IC_INTR_STAT_R_RD_REQ_BITS) {
    (void)hw->clr_tx_abrt;
    hw->data_cmd = statusByte;
    (void)hw->clr_rd_req;
  }
}

void setI2cTargetAddress(uint8_t address) {
  i2c_set_slave_mode(I2C, true, address);
}

void setupI2cTarget(uint8_t address) {
  gpio_set_function(PIN_WIRE0_SDA, GPIO_FUNC_I2C);
  gpio_set_function(PIN_WIRE0_SCL, GPIO_FUNC_I2C);
  gpio_pull_up(PIN_WIRE0_SDA);
  gpio_pull_up(PIN_WIRE0_SCL);

  i2c_init(I2C, SPEED_HZ);
  setI2cTargetAddress(address);

  i2c_hw_t *hw = i2c_get_hw(I2C);
  hw->rx_tl = 0;
  hw->intr_mask = I2C_IC_INTR_MASK_M_RX_FULL_BITS | I2C_IC_INTR_MASK_M_RD_REQ_BITS;
  int irq = I2C0_IRQ + i2c_get_index(I2C);
  irq_set_exclusive_handler(irq, onInterrupt);
  irq_set_enabled(irq, true);
}

bool readI2cTarget(uint8_t *byte, bool *isFirst) {
  if (readCount == writeCount) {
    return false;
  }
  uint16_t value = buffer[readCount % BUFFER_SIZE];
  readCount = readCount + 1;
  hw_set_bits(&i2c_get_hw(I2C)->intr_mask, I2C_IC_INTR_MASK_M_RX_FULL_BITS);
  *byte = value & I2C_IC_DATA_CMD_DAT_BITS;
  *isFirst = value & I2C_IC_DATA_CMD_FIRST_DATA_BYTE_BITS;
  return true;
}

void setI2cTargetStatus(uint8_t status) {
  statusByte = status;
}
