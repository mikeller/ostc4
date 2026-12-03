#include <stdlib.h>
#include <string.h>
#include "mock_hal.h"

MockHal mock;

void mock_reset(void)
{
	memset(&mock, 0, sizeof(mock));
	mock.ready[0] = MOCK_NACK;
	mock.ready[1] = MOCK_NACK;
	mock.initResult = HAL_OK;
	mock.sda = GPIO_PIN_SET;
	mock.readDurationMs = 14;		/* 129 bytes at 88 kHz */
	for (unsigned i = 0; i < sizeof(mock.scan) / sizeof(mock.scan[0]); i++)
		mock.scan[i] = MOCK_NACK;
	mock.scanTrialsMin = 0xFFFFFFFFu;
}

void mock_advance(uint32_t ms)
{
	mock.tick += ms;
}

void mock_queue_packet(const uint8_t *data, unsigned len)
{
	if (mock.numPackets >= MOCK_MAX_PACKETS || len > MOCK_PACKET_SIZE)
		abort();
	memset(mock.packets[mock.numPackets], 0, MOCK_PACKET_SIZE);
	memcpy(mock.packets[mock.numPackets], data, len);
	mock.numPackets++;
}

static void mock_log(char type, uint16_t addr, uint16_t size, const uint8_t *data)
{
	if (mock.scanPhase) {
		if (type == 'R')
			type = 'Q';
		else if (type == 'W')
			type = 'X';
		else if (type == 'r')
			type = 'y';
	}
	mock.counts[(unsigned char)type]++;
	if (mock.numLog < MOCK_LOG_SIZE) {
		MockEvent *e = &mock.log[mock.numLog++];
		e->type = type;
		e->addr = addr;
		e->size = size;
		memset(e->data, 0, sizeof(e->data));
		if (data)
			memcpy(e->data, data, size < sizeof(e->data) ? size : sizeof(e->data));
	}
}

static void mock_time(uint32_t ms)
{
	mock.tick += ms;
	mock.busMs += ms;
}

/* what the real HAL does with the handle for an outcome */
static HAL_StatusTypeDef mock_outcome(I2C_HandleTypeDef *hi2c, MockOutcome outcome, int isDeviceReady)
{
	switch (outcome) {
	case MOCK_ACK:
		return HAL_OK;
	case MOCK_NACK:
		return HAL_ERROR;
	case MOCK_TIMEOUT:
		return HAL_TIMEOUT;
	case MOCK_TIMEOUT_LOCKED:
		if (isDeviceReady) {
			hi2c->State = HAL_I2C_STATE_BUSY;
			hi2c->Lock = HAL_LOCKED;
		}
		return HAL_TIMEOUT;
	default:
		return HAL_BUSY;
	}
}

HAL_StatusTypeDef HAL_I2C_IsDeviceReady(I2C_HandleTypeDef *hi2c, uint16_t DevAddress, uint32_t Trials, uint32_t Timeout)
{
	MockOutcome outcome;

	mock.lastTrials = Trials;
	mock.lastTimeout = Timeout;
	mock_log('R', DevAddress, 0, NULL);
	if (mock.scanPhase) {
		if (Trials < mock.scanTrialsMin)
			mock.scanTrialsMin = Trials;
		if (Trials > mock.scanTrialsMax)
			mock.scanTrialsMax = Trials;
		if (Timeout > mock.scanTimeoutMax)
			mock.scanTimeoutMax = Timeout;
	}
	if (hi2c->State != HAL_I2C_STATE_READY || hi2c->Lock == HAL_LOCKED)
		return HAL_BUSY;
	if (mock.scanPhase)
		outcome = (DevAddress & 1u) == 0u && DevAddress < 256u ? mock.scan[DevAddress >> 1] : MOCK_NACK;
	else
		outcome = DevAddress == 0x94 ? mock.ready[0] : DevAddress == 0x96 ? mock.ready[1] : MOCK_NACK;
	mock_time(outcome == MOCK_NACK || outcome == MOCK_ACK ? 1 : 30);
	return mock_outcome(hi2c, outcome, 1);
}

HAL_StatusTypeDef HAL_I2C_Master_Transmit(I2C_HandleTypeDef *hi2c, uint16_t DevAddress, uint8_t *pData, uint16_t Size, uint32_t Timeout)
{
	MockOutcome outcome;

	(void)Timeout;
	mock_log('W', DevAddress, Size, pData);
	if (hi2c->State != HAL_I2C_STATE_READY || hi2c->Lock == HAL_LOCKED)
		return HAL_BUSY;
	outcome = DevAddress == 0x94 || DevAddress == 0x96 ? mock.write : MOCK_ACK;	/* other devices of the bus: the compass, the pressure sensor */
	mock_time(1);
	return mock_outcome(hi2c, outcome, 0);
}

HAL_StatusTypeDef HAL_I2C_Master_Receive(I2C_HandleTypeDef *hi2c, uint16_t DevAddress, uint8_t *pData, uint16_t Size, uint32_t Timeout)
{
	MockOutcome outcome;
	HAL_StatusTypeDef status;

	(void)Timeout;
	mock_log('r', DevAddress, Size, NULL);
	if (hi2c->State != HAL_I2C_STATE_READY || hi2c->Lock == HAL_LOCKED)
		return HAL_BUSY;
	if (DevAddress != 0x94 && DevAddress != 0x96) {	/* other devices of the bus */
		memset(pData, 0x5A, Size);
		mock_time(1);
		return HAL_OK;
	}
	outcome = mock.read[mock.numRead < MOCK_MAX_PACKETS + 2 ? mock.numRead : MOCK_MAX_PACKETS + 1];
	mock.numRead++;
	mock_time(mock.readDurationMs);
	status = mock_outcome(hi2c, outcome, 0);
	if (status == HAL_OK) {
		if (mock.nextPacket < mock.numPackets)
			memcpy(pData, mock.packets[mock.nextPacket++], Size);
		else
			memset(pData, mock.idleByte, Size);
	}
	return status;
}

HAL_StatusTypeDef HAL_I2C_Init(I2C_HandleTypeDef *hi2c)
{
	mock_log('I', 0, 0, NULL);
	if (mock.initResult == HAL_OK) {
		hi2c->State = HAL_I2C_STATE_READY;
		hi2c->Lock = HAL_UNLOCKED;
	}
	return mock.initResult;
}

HAL_StatusTypeDef HAL_I2C_DeInit(I2C_HandleTypeDef *hi2c)
{
	mock_log('D', 0, 0, NULL);
	hi2c->State = HAL_I2C_STATE_RESET;
	hi2c->Lock = HAL_UNLOCKED;
	return HAL_OK;
}

HAL_StatusTypeDef HAL_I2CEx_ConfigDigitalFilter(I2C_HandleTypeDef *hi2c, uint32_t DigitalFilter)
{
	(void)hi2c;
	(void)DigitalFilter;
	mock_log('F', 0, 0, NULL);
	return HAL_OK;
}

GPIO_PinState HAL_GPIO_ReadPin(GPIO_TypeDef *GPIOx, uint16_t GPIO_Pin)
{
	(void)GPIOx;
	(void)GPIO_Pin;
	return mock.sda;
}

void HAL_GPIO_WritePin(GPIO_TypeDef *GPIOx, uint16_t GPIO_Pin, GPIO_PinState PinState)
{
	(void)GPIOx;
	(void)PinState;
	mock_log('G', GPIO_Pin, 0, NULL);
	if (GPIO_Pin != GPIO_PIN_8)		/* I2Cx_SCL_PIN, the clock pulses of the existing recovery */
		mock.gpioWritesOtherThanScl++;
}

uint32_t HAL_GetTick(void)
{
	return mock.tick;
}

void HAL_Delay(uint32_t Delay)
{
	mock.counts['T']++;
	mock.tick += Delay;
}

void HAL_I2C_ManualControl_MspInit(void)
{
	mock.counts['M']++;
}

void scheduleSpecial_Evaluate_DataSendToSlave(void)
{
	mock.counts['S']++;
}
