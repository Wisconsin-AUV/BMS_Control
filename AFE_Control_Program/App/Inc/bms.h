/*
 * bms.h
 *
 *  Created on: Nov 15, 2026
 *      Author: Noah Brueske
 */

#ifndef INC_BMS_H_
#define INC_BMS_H_

#include "stm32g4xx_hal.h"
#include "app_status.h"

app_status_t bms_init(I2C_HandleTypeDef *hi2c);

/*
 * FAULT MASKS
 * BMS FAULTS are faults checked and set by BMS logic
 * AFE FAULTS are faults set automatically by the AFE
 */

// faults that should turn off CHG (0 - 9)
#define BMS_FAULT_CELL_OV (1 << 0)
#define BMS_FAULT_TEMP_CHG (1 << 1)
// faults that should turn off DSG (10 - 19)
#define AFE_FAULT_OCD (1 << 10)
#define BMS_FAULT_CELL_UV (1 << 11)
#define AFE_FAULT_SCD (1 << 12)
#define AFE_FAULT_UV (1 << 13)
#define BMS_FAULT_TEMP_DSG (1 << 14)
// other faults (20 - 29)
#define AFE_FAULT_INTERNAL_CHIP (1 << 20)
#define AFE_FAULT_DSG_FET_SWAP (1 << 21)
#define AFE_FAULT_CHG_FET_SWAP (1 << 22)
#define AFE_FAULT_OVERD_ALERT (1 << 23)

/*
 * Protection limits
 */
#define MAX_CELL_VOLTAGE_mV 4200
#define MIN_CELL_VOLTAGE_mV 2500
#define MAX_BATTERY_TEMP_CHARGE_C 50 // Cell surface 0C to 60C charge temp range
#define MAX_BATTERY_TEMP_DISCHARGE_C 70 // Cell surface -40C to 80C discharge temp range

/*
 * I2C
 */
#define MAX_RETRIES_I2C 5

/*
 * Sense Resistor
 */
#define SNS_RESISTOR_mOHMS 1
#endif /* INC_BMS_H_ */
