/*
 * bms.c
 *
 *  Created on: Nov 15, 2026
 *      Author: Noah Brueske
 *
 *      READ->CHECK->RESPOND
 */

#include "bms.h"
#include "bq76920.h"

/*
 * Global Variables
 */
uint32_t fault_mask_g = 0;

/*
 * Read System Status
 */
static app_status_t bms_read_system_status(bq_sys_stat_t *bq_sys_stat) {
	return bq_get_sys_stat(bq_sys_stat);
}

/*
 * reads the individual cell voltages
 */
static app_status_t bms_read_cell_voltages(bq_cell_voltage_mV_t *bq_cell_voltage_mV) {
	return bq_get_cell_voltages_mV(bq_cell_voltage_mV);
}

/*
 * Reads the pack current. Can only be done if CC reading is ready (read sys_stat first!)
 * Note that this is a 250mS average reading
 */
static app_status_t bms_read_pack_current(float *cc_reading_mA, bq_sys_stat_t *bq_sys_stat) {
	app_status_t status;
	float cc_reading_uV;
	// check if reading is actually available
	if (!bq_sys_stat->cc_ready) {
		return BMS_ERR_CC_NR;
	}
	// get reading (watch units)
	status = bq_get_cc_reading_uV(&cc_reading_uV);
	if (status != APP_OK) {
		return status;
	}
	*cc_reading_mA = cc_reading_uV / SNS_RESISTOR_mOHMS;
	return APP_OK;
}


/*
 * Reads Battery Temperature
 */
static app_status_t bms_read_temperature(float *temp_C) {
	return bq_get_temperature_reading_C(temp_C);
}

/*
 * Reads current FET states
 */
static app_status_t bms_read_fet_states(bool *CHG, bool *DCG) {
	return bq_get_fet_status(CHG, DCG);
}

/*
 *
 */
static app_status_t bms_check_sys_stat(bq_sys_stat_t *bq_sys_stat, uint32_t *fault_mask) {
	if (bq_sys_stat->device_xready) {
		*fault_mask |= AFE_FAULT_INTERNAL_CHIP;
	}
	if (bq_sys_stat->ocd) {
		*fault_mask |= AFE_FAULT_OCD;
	}
	if (bq_sys_stat->ov) {
		*fault_mask |= AFE_FAULT_CELL_OV;
	}
	if (bq_sys_stat->overd_alert) {
		*fault_mask |= AFE_FAULT_OVERD_ALERT;
	}
	if (bq_sys_stat->scd) {
		*fault_mask |= AFE_FAULT_SCD;
	}
	if (bq_sys_stat->uv) {
		*fault_mask |= AFE_FAULT_UV;
	}
	return APP_OK;
}

/*
 * compares cell voltages to over and under voltage limits. Sets faults accordingly
 */
static app_status_t bms_check_cell_voltages(bq_cell_voltage_mV_t *bq_cell_voltage_mV, uint32_t *fault_mask) {

	// check voltage levels
	for (int i = 0; i < NUM_CELLS; i++) {
		// check OV
		if (bq_cell_voltage_mV->cell_voltage_mV[i] > MAX_CELL_VOLTAGE_mV) {
			// add that fault to fault mask
			*fault_mask |= BMS_FAULT_CELL_OV;
		}
		// check UV
		if (bq_cell_voltage_mV->cell_voltage_mV[i] < MIN_CELL_VOLTAGE_mV) {
			// add that fault to fault mask
			*fault_mask |= BMS_FAULT_CELL_UV;
		}
	}

	return APP_OK;
}

/*
 * Usses the pack current to set faults accordingly
 * Positive = charging
 * Negative = Discharging TODO: confirm this :)
 */
static app_status_t bms_check_pack_current(float *cc_current_mA, uint32_t *fault_mask) {
	// TODO
	return APP_OK;
}

/*
 * Checks temperature and sets faults accordingly
 */
static app_status_t bms_check_temperature(float *temp_C, uint32_t *fault_mask) {
	if (*temp > MAX_BATTERY_TEMP_CHARGE_C) {
		*fault_mask |= BMS_FAULT_TEMP_CHG;
	}
	if (*temp > MAX_BATTERY_TEMP_DISCHARGE_C) {
		*fault_mask |= BMS_FAULT_TEMP_DSG;
	}
	return APP_OK;
}

/*
 * PUBLIC FUNTIONS
 */

/*
 * Initialize BMS and its dependancies
 */
app_status_t bms_init(I2C_HandleTypeDef *hi2c) {
	return bq_init(hi2c);
}

/*
 * Main BMS logic
 */
app_status_t bms_loop() {

	/*
	 * READ
	 */

	// SYS STAT
	app_status_t sys_stat_status = APP_OK;
	static uint32_t sys_stat_error_count_r = 0;
	bq_sys_stat_t bq_sys_stat;
	// read and verify
	sys_stat_status = bms_read_system_status(&bq_sys_stat);
	if (sys_stat_status != APP_OK) {
		sys_stat_error_count_r++;
	} else {
		sys_stat_error_count_r = 0; // reset error count if succesfull
	}

	// CELL VOLTAGES
	app_status_t cell_voltage_status = APP_OK;
	static uint32_t cell_voltage_error_count_r = 0;
	bq_cell_voltage_mV_t bq_cell_voltage_mV;
	// read and verify
	cell_voltage_status = bms_read_cell_voltages(&bq_cell_voltage_mV);
	if (cell_voltage_status != APP_OK) {
		cell_voltage_error_count_r++;
	} else {
		cell_voltage_error_count_r = 0; // reset error count if succesfull
	}

	// PACK CURRENT
	app_status_t pack_current_status = APP_OK;
	static uint32_t pack_current_error_count_r = 0;
	float cc_reading_mA;
	// read and verify -> can only be read when sys_stat reading is valid (needs CC_READY bit)
	if (sys_stat_status != APP_OK) {
		pack_current_status = sys_stat_status; //inherit sys_stat error (since current reading depends on sys_stat)
		pack_current_error_count_r++;
	} else {
		pack_current_status = bms_read_pack_current(&cc_reading_mA, &bq_sys_stat);
		if (pack_current_status == BMS_ERR_CC_NR) {
			// TODO: add timer instead of incremenating error count?
		} else if (pack_current_status != APP_OK) {
			pack_current_error_count_r++;
		} else {
			pack_current_error_count_r = 0; // reset error count if succesfull
			bq_sys_stat_t sys_stat = {}; // default all values to false
			sys_stat.cc_ready = true;// want to clear the CC ready bit
			pack_current_status = bq_clear_sys_stat(&sys_stat);
		}
	}

	// TEMPERATURE
	app_status_t temperature_status = APP_OK;
	static uint32_t temperature_error_count_r = 0;
	float temp_C;
	// read and verify
	temperature_status = bms_read_temperature(&temp_C);
	if (temperature_status != APP_OK) {
		temperature_error_count_r++;
	} else {
		temperature_error_count_r = 0; // reset error count if succesfull
	}

	// FET STATES
	app_status_t fet_status = APP_OK;
	static uint32_t fet_error_count_r = 0;
	bool CHG;
	bool DSG;
	// read and verify
	fet_status = bms_read_fet_states(&CHG, &DSG);
	if (fet_status != APP_OK) {
		fet_error_count_r++;
	} else {
		fet_error_count_r = 0; // reset error count if succesfull
	}


	/*
	 * Check
	 */
	if (sys_stat_status == APP_OK) {
		bms_check_sys_stat(&bq_sys_stat, &fault_mask_g);
	}
	if (cell_voltage_status == APP_OK) {
		bms_check_cell_voltages(&bq_cell_voltage_mV, &fault_mask_g);
	}
	if (pack_current_status == APP_OK) {
		bms_check_current(&cc_reading_mA, &fault_mask_g);
	}
	if (temperature_status == APP_OK) {
		bms_check_temperature(&temp_C, &fault_mask_g);
	}
	/*
	 * RESPOND
	 */

	return APP_OK;
}





