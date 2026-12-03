/* Minimal replacement for stm32f4xx_hal.h of the host test of the BNO08x probe: only what the RTE sources which are compiled by the test use */
#ifndef SHIM_STM32F4XX_HAL_H
#define SHIM_STM32F4XX_HAL_H

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdbool.h>

#define __IO volatile

typedef enum {
	HAL_OK       = 0x00U,
	HAL_ERROR    = 0x01U,
	HAL_BUSY     = 0x02U,
	HAL_TIMEOUT  = 0x03U
} HAL_StatusTypeDef;

typedef enum {
	HAL_UNLOCKED = 0x00U,
	HAL_LOCKED   = 0x01U
} HAL_LockTypeDef;

typedef enum {
	HAL_I2C_STATE_RESET   = 0x00U,
	HAL_I2C_STATE_READY   = 0x20U,
	HAL_I2C_STATE_BUSY    = 0x24U,
	HAL_I2C_STATE_BUSY_TX = 0x21U,
	HAL_I2C_STATE_BUSY_RX = 0x22U
} HAL_I2C_StateTypeDef;

typedef enum {
	GPIO_PIN_RESET = 0,
	GPIO_PIN_SET
} GPIO_PinState;

typedef struct {
	uint32_t SR1;
	uint32_t SR2;
} I2C_TypeDef;

typedef struct {
	uint32_t dummy;
} GPIO_TypeDef;

typedef struct {
	uint32_t ClockSpeed;
	uint32_t DutyCycle;
	uint32_t OwnAddress1;
	uint32_t AddressingMode;
	uint32_t DualAddressMode;
	uint32_t OwnAddress2;
	uint32_t GeneralCallMode;
	uint32_t NoStretchMode;
} I2C_InitTypeDef;

typedef struct {
	I2C_TypeDef *Instance;
	I2C_InitTypeDef Init;
	HAL_LockTypeDef Lock;
	volatile HAL_I2C_StateTypeDef State;
	volatile uint32_t ErrorCode;
} I2C_HandleTypeDef;

typedef struct {
	uint8_t Hours;
	uint8_t Minutes;
	uint8_t Seconds;
	uint8_t TimeFormat;
	uint32_t SubSeconds;
	uint32_t SecondFraction;
	uint32_t DayLightSaving;
	uint32_t StoreOperation;
} RTC_TimeTypeDef;

typedef struct {
	uint8_t WeekDay;
	uint8_t Month;
	uint8_t Date;
	uint8_t Year;
} RTC_DateTypeDef;

#define I2C1                         ((I2C_TypeDef *)0x1)
#define GPIOB                        ((GPIO_TypeDef *)0x2)
#define GPIO_PIN_8                   (0x0100u)
#define GPIO_PIN_9                   (0x0200u)
#define I2C_ADDRESSINGMODE_7BIT      (0x4000u)
#define I2C_DUALADDRESS_DISABLE      (0u)
#define I2C_DUTYCYCLE_2              (0u)
#define I2C_GENERALCALL_DISABLED     (0u)
#define I2C_NOSTRETCH_DISABLED       (0u)

HAL_StatusTypeDef HAL_I2C_Init(I2C_HandleTypeDef *hi2c);
HAL_StatusTypeDef HAL_I2C_DeInit(I2C_HandleTypeDef *hi2c);
HAL_StatusTypeDef HAL_I2CEx_ConfigDigitalFilter(I2C_HandleTypeDef *hi2c, uint32_t DigitalFilter);
HAL_StatusTypeDef HAL_I2C_IsDeviceReady(I2C_HandleTypeDef *hi2c, uint16_t DevAddress, uint32_t Trials, uint32_t Timeout);
HAL_StatusTypeDef HAL_I2C_Master_Transmit(I2C_HandleTypeDef *hi2c, uint16_t DevAddress, uint8_t *pData, uint16_t Size, uint32_t Timeout);
HAL_StatusTypeDef HAL_I2C_Master_Receive(I2C_HandleTypeDef *hi2c, uint16_t DevAddress, uint8_t *pData, uint16_t Size, uint32_t Timeout);
GPIO_PinState HAL_GPIO_ReadPin(GPIO_TypeDef *GPIOx, uint16_t GPIO_Pin);
void HAL_GPIO_WritePin(GPIO_TypeDef *GPIOx, uint16_t GPIO_Pin, GPIO_PinState PinState);
uint32_t HAL_GetTick(void);
void HAL_Delay(uint32_t Delay);

#endif /* SHIM_STM32F4XX_HAL_H */
