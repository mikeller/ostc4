///////////////////////////////////////////////////////////////////////////////
/// -*- coding: UTF-8 -*-
///
/// \file   Discovery/Inc/data_exchange_main.h
/// \brief  Header file for communciation of Master with second CPU
/// \author heinrichs weikamp gmbh
/// \date   13-Oct-2014
///
/// $Id$
///////////////////////////////////////////////////////////////////////////////
/// \par Copyright (c) 2014-2018 Heinrichs Weikamp gmbh
///
///     This program is free software: you can redistribute it and/or modify
///     it under the terms of the GNU General Public License as published by
///     the Free Software Foundation, either version 3 of the License, or
///     (at your option) any later version.
///
///     This program is distributed in the hope that it will be useful,
///     but WITHOUT ANY WARRANTY; without even the implied warranty of
///     MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
///     GNU General Public License for more details.
///
///     You should have received a copy of the GNU General Public License
///     along with this program.  If not, see <http://www.gnu.org/licenses/>.
//////////////////////////////////////////////////////////////////////////////

/* Define to prevent recursive inclusion -------------------------------------*/
#ifndef DATA_EXCHANGE_MAIN_H
#define DATA_EXCHANGE_MAIN_H

/* Includes ------------------------------------------------------------------*/
#include <stdint.h>
#include "data_exchange.h"
#ifdef HAVE_DEBUG_VIEW
#include "bnoProbeData.h"
#endif

/* Exported functions --------------------------------------------------------*/

void DataEX_set_update_RTE_not_power_on(void);
uint8_t DataEX_was_power_on(void);
void DataEX_init(void);
uint8_t DataEX_call(void);
uint32_t DataEX_time_elapsed_ms(uint32_t ticksstart,uint32_t ticksnow);

uint32_t get_num_SPI_CALLBACKS(void);
SDataExchangeSlaveToMaster* get_dataInPointer(void);
void DataEX_copy_to_LifeData(_Bool *modeChangeFlag);
void DataEX_copy_to_deco(void);
void DateEx_copy_to_dataOut(void);
void DataEX_merge_devicedata(void);
uint32_t DataEX_lost_connection_count(void);
void DataEX_control_connection_while_asking_for_sleep(void);
uint8_t DataEX_check_RTE_version__needs_update(void);
void setAvgDepth(SDiveState *pStateReal);
uint8_t DataEX_external_ADC_Present(void);
void DataEX_helper_Get_ID_Of_O2_Diluent(uint8_t* pIdO2, uint8_t* pIdDiluent);

SDataReceiveFromMaster * dataOutGetPointer(void);

uint16_t DataEX_debug_data(uint16_t *dataOut20x5);

void DataEX_setExtInterface_Cmd(uint16_t Cmd,uint8_t sensorId);

#ifdef HAVE_DEBUG_VIEW
/* To be called every time the surface debug page is drawn: asks the RTE for a probe of the BNO08x (once, when the page was not shown for a while) and returns what the RTE
 * reported. Returns 0 on an OSTC 4, which has no BNO08x */
const SBnoProbeInfo* DataEX_bnoProbeShown(void);
#endif

/* Link-time mock-or-real dispatch. Production builds link
 * data_exchange_spi_real.c (real SPI-DMA call); RENODE_BUILD links
 * cpu2_mock.c (synchronous fill from deterministic surface values).
 * Selection is at CMake target level so data_exchange_main.c stays
 * bit-identical between production and sim. See
 * docs/superpowers/specs/2026-05-06-mock-mode-decision-design.md §5.1. */
void data_exchange_perform_spi_dispatch(SDataReceiveFromMaster *out, SDataExchangeSlaveToMaster *in);

#endif /* DATA_EXCHANGE_MAIN_H */
