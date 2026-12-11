#ifndef __MYI2C_
#define __MYI2C_

#include <stdbool.h>
#include <stdint.h>

/* 0空闲，1发送寄存器，2接收数据，3完成，4错误 */
extern volatile uint8_t i2c_read_state;

void myI2C_ReadByte(uint8_t addr, uint8_t reg, uint8_t *data);
void myI2C_ReadBytes(uint8_t addr, uint8_t reg, uint8_t *buf, uint16_t len);
void myI2C_WriteByte(uint8_t addr, uint8_t reg, uint8_t data);
void myI2C_WriteBytes(uint8_t addr, uint8_t reg, uint8_t *buf, uint16_t len);

bool I2c_sync_init(void);
bool I2c_done_wait(void);
bool I2c_read_start(uint8_t addr,
                    uint8_t reg,
                    uint8_t *buf,
                    uint16_t len);

#endif
