/*
 * bq76920.h
 *
 *  Created on: Nov 15, 2026
 *      Author: Noah Brueske
 */

#ifndef INC_BQ76920_H_
#define INC_BQ76920_H_

#include "stm32g4xx_hal.h"
#include "app_status.h"
#include <stdbool.h>

#define NUM_CHANNELS 5 // Channel 4 is not used -> {cell1, cell2, cell3, Unused, cell4}
#define NUM_CELLS 4 // using 4s

// values remain latched until cleared
typedef struct {
	bool cc_ready; // Indicates that a fresh coulomb counter reading is available.
	bool device_xready; // Internal chip fault indicator. When this bit is set to 1, it should be cleared by the host.
	bool overd_alert; //  External pull-up on the ALERT pin indicator. Only active when ALERT pin is not already being driven high by the AFE.
	bool uv; //  Undervoltage fault event indicator.
	bool ov; // Overvoltage fault event indicator
	bool scd; // Short circuit in discharge fault event indicator.
	bool ocd; // Over current in discharge fault event indicator.
} bq_sys_stat_t;

typedef struct {
	int16_t cell_voltage_mV[NUM_CELLS]; // channel 4 is shorted (since we are only using 4 cells). -> {cell1, cell2, cell3, Unused, Cell4}
} bq_cell_voltage_mV_t;

typedef struct {
	bool cells[NUM_CHANNELS]; // channels 1 - 5 {cell1, cell2, cell3, Unused, cell4}
} bq_cell_bal_t;


app_status_t bq_init(I2C_HandleTypeDef *hi2c);
app_status_t bq_get_sys_stat(bq_sys_stat_t *bq_sys_stat);
app_status_t bq_get_cell_voltages_mV(bq_cell_voltage_mV_t *bq_cell_voltage_mV);
app_status_t bq_set_cell_bal(bq_cell_bal_t *bq_cell_bal);
app_status_t bq_get_battery_voltage_mV(uint16_t *battery_voltage_mV);
app_status_t bq_get_temperature_reading_C(float *temperature_C);
app_status_t bq_get_cc_reading_uV(float *cc_reading_uV);
app_status_t bq_get_fet_status(bool *CHG, bool *DSG);
app_status_t bq_set_dsg(bool on);
app_status_t bq_set_chg(bool on);
app_status_t bq_clear_sys_stat(bq_sys_stat_t *sys_stat);

/*
 * SYS_STAT MASKS
 */
// bit masks (these bits remain latched to 1 if not cleared)
#define BQ_MASK_CC_READY (1 << 7) // Indicates that a fresh coulomb counter reading is available
#define BQ_MASK_DEVICE_XREADY (1 << 5) // Internal chip fault indicator. When this bit is set to 1, it should be cleared by the host.
#define BQ_MASK_OVRD_ALERT (1 << 4) //  External pull-up on the ALERT pin indicator. Only active when ALERT pin is not already being driven high by the AFE itself.
#define BQ_MASK_UV (1 << 3) // Undervoltage fault event indicator
#define BQ_MASK_OV (1 << 2) // Overvoltage fault event indicator
#define BQ_MASK_SCD (1 << 1) // Short circuit in discharge fault event indicator.
#define BQ_MASK_OCD (1 << 0) // Over current in discharge fault event indicator.

#endif /* INC_BQ76920_H_ */
