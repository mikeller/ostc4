#include "baseCPU2.h"
#include "i2c.h"
#include "scheduler.h"
#include "configuration.h"

/* Private typedef -----------------------------------------------------------*/
/* Private define ------------------------------------------------------------*/
/* Private macro -------------------------------------------------------------*/


//  ===============================================================================
//	I2C addresses - see i2c.h
//  ===============================================================================

I2C_HandleTypeDef I2cHandle;


/*
static void I2C_Error_Handler(void)
{
  while(1)
  {
  }
}
*/

GPIO_PinState HAL_I2C_Read_Data_PIN(void)
{
	return HAL_GPIO_ReadPin(I2Cx_SDA_GPIO_PORT,I2Cx_SDA_PIN);
}

void HAL_I2C_Send_One_CLOCK(void)
{
	HAL_GPIO_WritePin(I2Cx_SCL_GPIO_PORT, I2Cx_SCL_PIN, GPIO_PIN_RESET);
	HAL_Delay(1); 
	HAL_GPIO_WritePin(I2Cx_SCL_GPIO_PORT, I2Cx_SCL_PIN, GPIO_PIN_SET);
	HAL_Delay(1);
}

GPIO_PinState MX_I2C1_TestAndClear(void)
{
	GPIO_PinState retval;
	uint8_t repeatcnt = 3;

	I2C_DeInit();
	HAL_I2C_ManualControl_MspInit();
	
/* The SDA line is expected to be HIGH if no com is pending => send dummy clock signals if that is not the case */
	do
	{
		for(int i=0; i<20;i++)
		{
			if(HAL_I2C_Read_Data_PIN() == GPIO_PIN_RESET)
				HAL_I2C_Send_One_CLOCK();
			else
				break;
		}
		retval = HAL_I2C_Read_Data_PIN();
	}while ((repeatcnt-- > 0) && (retval != GPIO_PIN_SET));

	return retval;
}

HAL_StatusTypeDef MX_I2C1_Init(void)
{
  I2cHandle.Instance             = I2Cx;
  I2cHandle.Init.AddressingMode  = I2C_ADDRESSINGMODE_7BIT;
  I2cHandle.Init.ClockSpeed      = 88000; /* Reduced to avoid behavior described in errata: Mismatch on the “Setup time for a repeated Start condition” */
  I2cHandle.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;
  I2cHandle.Init.DutyCycle       = I2C_DUTYCYCLE_2;				/* don't care if not in fast mode */
  I2cHandle.Init.GeneralCallMode = I2C_GENERALCALL_DISABLED;
  I2cHandle.Init.NoStretchMode   = I2C_NOSTRETCH_DISABLED;
  I2cHandle.Init.OwnAddress1     = 0x01;						/* don't care because of master mode */

/* According to documentation setting filters before I2C initialization is recommended */
	/* HAL_I2CEx_AnalogFilter_Config(&I2cHandle, I2C_ANALOGFILTER_ENABLED); */
	HAL_I2CEx_ConfigDigitalFilter(&I2cHandle,0x0F);

	global.I2C_SystemStatus = HAL_I2C_Init(&I2cHandle);

	if(global.dataSendToSlavePending)
	{
		scheduleSpecial_Evaluate_DataSendToSlave();
	}
	return global.I2C_SystemStatus;
}


void I2C_DeInit(void)
{
	HAL_I2C_DeInit(&I2cHandle);
}

static uint8_t i2c_errors = 0;

void I2C_Error_count(void)
{
	i2c_errors++;
}


HAL_StatusTypeDef I2C_Master_Transmit(  uint16_t DevAddress, uint8_t *pData, uint16_t Size)
{
	if(global.I2C_SystemStatus != HAL_OK)
		return global.I2C_SystemStatus;

	global.I2C_SystemStatus = HAL_I2C_Master_Transmit(&I2cHandle, DevAddress,  pData, Size, 10);
	if(global.I2C_SystemStatus != HAL_OK)
	{
		I2C_Error_count();
	}
	
	return global.I2C_SystemStatus;
}

HAL_StatusTypeDef I2C_Master_Receive(  uint16_t DevAddress, uint8_t *pData, uint16_t Size)
{
	if(global.I2C_SystemStatus != HAL_OK)
		return global.I2C_SystemStatus;

	global.I2C_SystemStatus = HAL_I2C_Master_Receive(&I2cHandle, DevAddress,  pData, Size, 10);
	if(global.I2C_SystemStatus != HAL_OK)
	{
		I2C_Error_count();
	}

	return global.I2C_SystemStatus;
}

#ifdef HAVE_DEBUG_VIEW
/* Helpers of the read only probe of the BNO08x (see bnoProbe.c).
 * They use the HAL directly. They neither depend on nor change global.I2C_SystemStatus and they do not count errors: a device which does not answer is
 * the normal result of a probe and must not make the compass, the pressure sensor and the battery gauge believe that the bus is broken.
 * Only I2C_Probe_Recover() changes global.I2C_SystemStatus, as MX_I2C1_Init() does it.
 *
 * The result is I2C_PROBE_NACK for the normal "nobody there": the HAL reports HAL_ERROR and has left the handle in the state ready and unlocked.
 * Anything else is a fault of the bus: HAL_TIMEOUT, HAL_BUSY, or HAL_ERROR with a handle which is not ready or still locked. HAL_I2C_IsDeviceReady() does
 * not unlock the handle after a time out, so the bus has to be reset (I2C_Probe_Recover()) after a fault. */

#define I2C_PROBE_READY_TIMEOUT_MS	5u
#define I2C_PROBE_READY_TRIALS		2u
#define I2C_PROBE_DATA_TIMEOUT_MS	10u		/* as for the other devices of the bus */

static I2C_ProbeStatus_t I2C_Probe_Classify(HAL_StatusTypeDef status)
{
	if (status == HAL_OK)
		return I2C_PROBE_OK;

	if (status == HAL_ERROR && I2cHandle.State == HAL_I2C_STATE_READY && I2cHandle.Lock == HAL_UNLOCKED)
		return I2C_PROBE_NACK;

	return I2C_PROBE_FAULT;
}

/* Address and write bit, no data byte. DevAddress is the HAL address (7 bit address shifted left). Each trial is one start and one address on the bus */
I2C_ProbeStatus_t I2C_Probe_IsDeviceReadyTrials(uint16_t DevAddress, uint32_t Trials)
{
	return I2C_Probe_Classify(HAL_I2C_IsDeviceReady(&I2cHandle, DevAddress, Trials, I2C_PROBE_READY_TIMEOUT_MS));
}

I2C_ProbeStatus_t I2C_Probe_IsDeviceReady(uint16_t DevAddress)
{
	return I2C_Probe_IsDeviceReadyTrials(DevAddress, I2C_PROBE_READY_TRIALS);
}

I2C_ProbeStatus_t I2C_Probe_Transmit(uint16_t DevAddress, uint8_t *pData, uint16_t Size)
{
	return I2C_Probe_Classify(HAL_I2C_Master_Transmit(&I2cHandle, DevAddress, pData, Size, I2C_PROBE_DATA_TIMEOUT_MS));
}

I2C_ProbeStatus_t I2C_Probe_Receive(uint16_t DevAddress, uint8_t *pData, uint16_t Size)
{
	return I2C_Probe_Classify(HAL_I2C_Master_Receive(&I2cHandle, DevAddress, pData, Size, I2C_PROBE_DATA_TIMEOUT_MS));
}

/* Resets the bus like the recovery of the scheduler does, but without the 100 ms pauses */
void I2C_Probe_Recover(void)
{
	MX_I2C1_TestAndClear();
	I2C_DeInit();
	MX_I2C1_Init();
}
#endif /* HAVE_DEBUG_VIEW */
