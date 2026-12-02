/*
 * bq76920.c
 *
 *  Created on: Nov 15, 2026
 *      Author: Noah Brueske
 */

#include "bq76920.h"
#include "bq_details.h"

static I2C_HandleTypeDef *bq_hi2c;

/*
 * ADC values
 */
static uint16_t adc_gain_uv = 0;
static int16_t adc_offset_mV = 0;

/*
 * Temperature values
 */
// each index correlates temperature to resistance
const int16_t bq_temps_C[] = {-50, -40, -30, -20, -10, 0, 10, 20, 25, 30, 40, 50, 60, 70, 80, 85, 90, 100, 110};
const uint32_t bq_resistances_OHMS[] = {329500, 188500, 111300, 67770, 42470, 27280, 17960, 12090, 10000, 8313, 5872, 4160, 3020, 2228, 1668, 1451, 1266, 973, 757};
const uint8_t NUM_TEMP_VALS = sizeof(bq_temps_C) / sizeof(bq_temps_C[0]); // get number of elements

/*
 * PRIVATE FUNCTIONS
 */

/*
 * Reads value of designated register
 */
static app_status_t bq_read(uint8_t reg, uint8_t *buffer, uint16_t len) {

	if (HAL_I2C_Mem_Read(bq_hi2c, BQ_ADDR, reg, I2C_MEMADD_SIZE_8BIT, buffer, len, I2C_TIMEOUT_MS) != HAL_OK) {
		 return BQ_ERR_I2C;
	 }

	 return APP_OK;
}

/*
 * Writes value to designated register
 */
static app_status_t bq_write(uint8_t reg, uint8_t *buffer, uint16_t len) {

	if (HAL_I2C_Mem_Write(bq_hi2c, BQ_ADDR, reg, I2C_MEMADD_SIZE_8BIT, buffer, len, I2C_TIMEOUT_MS) != HAL_OK) {
		return BQ_ERR_I2C;
	}

	return APP_OK;
}

/*
 * Writes a 1 byte value to given register and confirms it was set correctly
 * @param mask the bits that should be compared after write
 */
static app_status_t bq_write_and_compare(uint8_t reg, uint8_t *buffer, uint8_t mask) {
	uint8_t read_value;
	// write given value to given register
	if (bq_write(reg, buffer, 1) != APP_OK) {
		return BQ_ERR_I2C;
	}
	// read back value from register
	if (bq_read(reg, &read_value, 1) != APP_OK) {
		return BQ_ERR_I2C;
	}
	//compare
	if ((*buffer & mask) != (read_value & mask)) {
		return BQ_ERR_VERIFY_REG_VAL;
	}

	return APP_OK;
}

/*
 * Interpolates the temperature reading by utilizing correlting Resistance/Temperature bounds and a known temperature reading
 */
static app_status_t bq_interpolate_temp_C(uint64_t RTS_ohms, float *temp_C) {
	int16_t temp_HOT = 0;
	int16_t temp_COLD = 0;
	uint32_t R_COLD = 0;
	uint32_t R_HOT = 0;
	float interp_fraction = 0;


	// check if resistance value is in range
	if (RTS_ohms > bq_resistances_OHMS[0] || RTS_ohms < bq_resistances_OHMS[NUM_TEMP_VALS - 1]) {
		return BQ_ERR_TEMP_OUT_OF_BOUNDS;
	}
	// find upper and lower resistance bounds that fit the given resistance and corresponding temperature readings
	for (int i = 0; i < NUM_TEMP_VALS - 1; i++) {
		if (RTS_ohms <= bq_resistances_OHMS[i] && RTS_ohms >= bq_resistances_OHMS[i+1]) {
			// grab bounds
			R_COLD = bq_resistances_OHMS[i];
			R_HOT = bq_resistances_OHMS[i+1];
			temp_COLD = bq_temps_C[i];
			temp_HOT = bq_temps_C[i+1];
			break; // break out of loop early
		}
	}

	// interpolate temperature from resistance values
	interp_fraction = (float)(RTS_ohms - R_HOT) / (R_COLD - R_HOT);
	*temp_C = (temp_COLD - temp_HOT) * interp_fraction + temp_HOT;

	return APP_OK;
}


/*
 * Initializes the AFE by grabing the i2c handle and setting its config values
 */
app_status_t bq_init(I2C_HandleTypeDef *hi2c) {

	HAL_StatusTypeDef hal_status;
	app_status_t app_status;
	uint8_t buff_cc_cfg = 0;
	uint8_t buff_sys_ctrl1 = 0;
	uint8_t buff_sys_ctrl2 = 0;
	uint8_t buff_prot1 = 0;
	uint8_t buff_prot2 = 0;
	uint8_t buff_prot3 = 0;
	uint8_t buff_adc_gain1 = 0;
	uint8_t buff_adc_gain2 = 0;
	uint8_t buff_adc_gain = 0;
	uint8_t buff_adc_offset = 0;
	uint8_t buff_uv_adc = 0;
	uint8_t buff_ov_adc = 0;


	// grab i2c handle and check if bq is ready
	bq_hi2c = hi2c;
	hal_status = HAL_I2C_IsDeviceReady(bq_hi2c, BQ_ADDR, I2C_NUM_TRIALS, I2C_TIMEOUT_MS);
	if (hal_status != HAL_OK) {
		return BQ_ERR_I2C;
	}

	/*
	 * SYS CONTROL 2 REGISTER INITIALIZATION (due this first to disable FETS initially)
	 */
	// keep OV, UV, OCD, and SCD delays
	buff_sys_ctrl2 &= ~BQ_MASK_DELAY_DIS;
	// Select continuous coulomb counter operation (can be set to 0 to enable one-shot mode)
	buff_sys_ctrl2 |= BQ_MASK_CC_EN;
	// fet discharge is disabled initially
	buff_sys_ctrl2 &= ~BQ_MASK_DSG_ON;
	// fet charge is disabled initially
	buff_sys_ctrl2 &= ~BQ_MASK_CHG_ON;
	// write to registers and confirm
	app_status = bq_write_and_compare(BQ_REG_SYS_CTRL2, &buff_sys_ctrl2, BQ_SYS_CTRL2_VERIFY_MASK);
	if (app_status != APP_OK) {
		return app_status;
	}

	/*
	 * CC_CFG REGISTER INITIALIZATION
	 */
	buff_cc_cfg = BQ_CC_CFG_VAL; // based on datasheet, cc_cfg reg should be initialized to this value
	app_status = bq_write_and_compare(BQ_REG_CC_CFG, &buff_cc_cfg, BQ_CC_CFG_VERIFY_MASK);
	if (app_status != APP_OK) {
		return app_status;
	}

	/*
	 * SYSTEM CONTROL 1 REGISTER INITIALIZATION
	 */
	// enable adc
	buff_sys_ctrl1 |= BQ_MASK_ADC_EN;
	// select temperature source -> thermistor (for TSx_HI and TSx_LO)
	buff_sys_ctrl1 |= BQ_MASK_TEMP_SEL;
	// write to register and confirm
	app_status = bq_write_and_compare(BQ_REG_SYS_CTRL1, &buff_sys_ctrl1, BQ_SYS_CTRL1_VERIFY_MASK);
	if (app_status != APP_OK) {
		return app_status;
	}

	/*
	 * PROTECT REGISTER INITIALIZATION TODO
	 */
	// set RSNS (want doubled thresh values)
	buff_prot1 |= BQ_MASK_RSNS;
	// set SCD delay: 0x1 -> 100us TODO modify after testing
	buff_prot1 &= ~BQ_MASK_SCD_D1;
	buff_prot1 |= BQ_MASK_SCD_D0;
	// set SCD threshold: 0x7 = 200mV TODO modify after testing
	buff_prot1 |= BQ_MASK_SCD_T2;
	buff_prot1 |= BQ_MASK_SCD_T1;
	buff_prot1 |= BQ_MASK_SCD_T0;
	// write to register PROTECT1 and confirm
	app_status = bq_write_and_compare(BQ_REG_PROTECT1, &buff_prot1, BQ_PROTECT1_VERIFY_MASK);
	if (app_status != APP_OK) {
		return app_status;
	}
	// set OCD delay: 0x5 = 320mS TODO modify after testing
	buff_prot2 |= BQ_MASK_OCD_D2;
	buff_prot2 &= ~BQ_MASK_OCD_D1;
	buff_prot2 |= BQ_MASK_OCD_D0;
	// set ocd thresh: 0xC = 83mV TODO modify after testing
	buff_prot2 |= BQ_MASK_OCD_T3;
	buff_prot2 |= BQ_MASK_OCD_T2;
	buff_prot2 &= ~BQ_MASK_OCD_T1;
	buff_prot2 &= ~BQ_MASK_OCD_T0;
	// write to register PROTECT2
	app_status = bq_write_and_compare(BQ_REG_PROTECT2, &buff_prot2, BQ_PROTECT2_VERIFY_MASK);
	if (app_status != APP_OK) {
		return app_status;
	}
	// set UV delay: 0x2 = 8s TODO modify after testing
	buff_prot3 |= BQ_MASK_UV_D1;
	buff_prot3 &= ~BQ_MASK_UV_D0;
	// set OV delay 0x3 = 8s TODO modify after testing
	buff_prot3 |= BQ_MASK_OV_D1;
	buff_prot3 |= BQ_MASK_OV_D0;
	// write to register PROTECT 3 and confirm
	app_status = bq_write_and_compare(BQ_REG_PROTECT3, &buff_prot3, BQ_PROTECT3_VERIFY_MASK);
	if (app_status != APP_OK) {
		return app_status;
	}

	/*
	 * GET ADC GAIN
	 */
	// read adc gain
	if (bq_read(BQ_REG_ADC_GAIN1, &buff_adc_gain1, 1) != APP_OK) {
		return BQ_ERR_I2C;
	}
	if (bq_read(BQ_REG_ADC_GAIN2, &buff_adc_gain2, 1) != APP_OK) {
		return BQ_ERR_I2C;
	}
	// build adc gain buffer from read values
	buff_adc_gain |= (buff_adc_gain1 & BQ_MASK_ADC_GAIN_B4) << 1; // grab bit 4 and move it to the correct position
	buff_adc_gain |= (buff_adc_gain1 & BQ_MASK_ADC_GAIN_B3) << 1;
	buff_adc_gain |= (buff_adc_gain2 & BQ_MASK_ADC_GAIN_B2) >> 5;
	buff_adc_gain |= (buff_adc_gain2 & BQ_MASK_ADC_GAIN_B1) >> 5;
	buff_adc_gain |= (buff_adc_gain2 & BQ_MASK_ADC_GAIN_B0) >> 5;
	adc_gain_uv = buff_adc_gain + 365; //add 365 based on datasheet

	/*
	 * GET ADC OFFSET
	 */
	// read adc offset (returns correct 8-bit value)
	if (bq_read(BQ_REG_ADC_OFFSET, &buff_adc_offset, 1) != APP_OK) {
		return BQ_ERR_I2C;
	}
	adc_offset_mV = (int8_t)buff_adc_offset; // adc_offset_mV is a signed value.

	/*
	 * SET UV ADC (USE GAIN AND OFFSET)
	 */
	uint32_t uv_adc = (UNDER_VOLTAGE_MV - adc_offset_mV) * 1000 / (adc_gain_uv); // calculation based on datasheet
	// confirm that top two bits are 01 (of 14 bit value)
	if ((uv_adc >> 12) != 1) {
		return BQ_ERR_UV_CALC;
	}
	buff_uv_adc = (uv_adc >> 4); // only want middle 8 bits (11 - 4) (datasheet)
	// send uv
	app_status = bq_write_and_compare(BQ_REG_UV_TRIP, &buff_uv_adc, BQ_UV_VERIFY_MASK);
	if (app_status != APP_OK) {
		return app_status;
	}

	/*
	 * SET OV ADC (USE GAIN AND OFFSET)
	 */
	uint32_t ov_adc = (OVER_VOLTAGE_MV - adc_offset_mV)*1000 / (adc_gain_uv); // calculations based on datasheet
	// confirm that top two bits are 10 (of 14 bit value)
	if ((ov_adc >> 12) != 2) {
		return BQ_ERR_OV_CALC;
	}
	buff_ov_adc = (ov_adc >> 4); // want bits 11-4
	app_status = bq_write_and_compare(BQ_REG_OV_TRIP, &buff_ov_adc, BQ_OV_VERIFY_MASK);
	if (app_status != APP_OK) {
		return app_status;
	}

	return APP_OK;
}

/*
 * Returns sys_stat values
 */
app_status_t bq_get_sys_stat(bq_sys_stat_t *bq_sys_stat) {
	uint8_t buffer;

	// read value
	if (bq_read(BQ_REG_SYS_STAT, &buffer, sizeof(buffer)) != APP_OK) {
		return BQ_ERR_I2C;
	}

	// Fill struct with values that were read
	bq_sys_stat->cc_ready = (buffer & BQ_MASK_CC_READY) != 0;
	bq_sys_stat->device_xready = (buffer & BQ_MASK_DEVICE_XREADY) != 0;
	bq_sys_stat->ocd = (buffer & BQ_MASK_OCD) != 0;
	bq_sys_stat->ov = (buffer & BQ_MASK_OV) != 0;
	bq_sys_stat->overd_alert = (buffer & BQ_MASK_OVRD_ALERT) != 0;
	bq_sys_stat->scd = (buffer & BQ_MASK_SCD) != 0;
	bq_sys_stat->uv = (buffer & BQ_MASK_UV) != 0;

	return APP_OK;
}

/*
 * Returns Cell Voltages in terms of mV
 */
app_status_t bq_get_cell_voltages_mV(bq_cell_voltage_mV_t *bq_cell_voltage_mV) {
	int16_t cell_mV;
	uint8_t buffer_cell_adc[NUM_CHANNELS*2]; // need BOTH HI and LO
	uint16_t cell_adc_final = 0;
	int16_t cell_voltage_mV[NUM_CHANNELS];

	// read all upper and lower adc values
	if (bq_read(BQ_REG_VC1, buffer_cell_adc, sizeof(buffer_cell_adc)) != APP_OK) { // returns HI and THEN LO for each cell.
		return BQ_ERR_I2C;
	}

	// build complete adc_value for each cell
	for (int i = 0; i < NUM_CHANNELS; i++) {
		cell_adc_final = (buffer_cell_adc[i*2] & ~BQ_RESERVED_BITS_MASK_TOP_2) << 8; // HI value. Mask reserved bits and shift over 8 bits (HI represents top 8 bits)
		cell_adc_final |= buffer_cell_adc[i*2 + 1]; // Lo value. Keep as is (first 8 bits)
		// convert to mV (use formula given in datasheet -> V(cell) = GAIN x ADC(cell) + OFFSET. Keep units in mid
		cell_mV = adc_gain_uv * cell_adc_final / 1000 + adc_offset_mV; // divide by 1000 to convert uV to mV
		// store value
		cell_voltage_mV[i] = cell_mV;
	}

	// only want cells 1-3 & 5
	bq_cell_voltage_mV->cell_voltage_mV[0] = cell_voltage_mV[0];
	bq_cell_voltage_mV->cell_voltage_mV[1] = cell_voltage_mV[1];
	bq_cell_voltage_mV->cell_voltage_mV[2] = cell_voltage_mV[2];
	bq_cell_voltage_mV->cell_voltage_mV[3] = cell_voltage_mV[4];

	return APP_OK;
}

/*
 * Returns the entire batteries voltage in mV
 */
app_status_t bq_get_battery_voltage_mV(uint16_t *battery_voltage_mV) {
	uint8_t buffer_battery_adc[2]; // need both upper and lower part of adc reading
	uint16_t battery_adc_final = 0;

	// read upper and lower adc value
	if (bq_read(BQ_REG_BAT, buffer_battery_adc, sizeof(buffer_battery_adc)) != APP_OK) {
		return BQ_ERR_I2C;
	}

	// grab adc value (HI is read first and LO is read second)
	battery_adc_final = (buffer_battery_adc[0] << 8);
	battery_adc_final |= (buffer_battery_adc[1]);

	// convert to mV -> V(BAT) = 4 × GAIN × ADC(cell) + (#Cells x OFFSET) -> datasheet (keep units in mind)
	*battery_voltage_mV = (4 * adc_gain_uv * battery_adc_final / 1000) + (NUM_CELLS * adc_offset_mV); // divide by 1000 to convert uv to mV

	return APP_OK;
}

/*
 * Returns the temperature reading of selected device in Celcius
 */
app_status_t bq_get_temperature_reading_C(float *temperature_C) {
	uint8_t buffer_temp_adc[2];
	uint16_t temp_adc_final;
	app_status_t app_status;
	// read upper and lower adc value
	if (bq_read(BQ_REG_TEMP, buffer_temp_adc, sizeof(buffer_temp_adc)) != APP_OK) {
		return BQ_ERR_I2C;
	}

	// grab adc value (HI is read first and LO is read second)
	temp_adc_final = ((buffer_temp_adc[0] & ~BQ_RESERVED_BITS_MASK_TOP_2) << 8); // top 2 bits are reserved
	temp_adc_final |= buffer_temp_adc[1];

	int64_t V_TSX_uV = temp_adc_final * 382; // VTSX calculation based on datasheet.
	if (V_TSX_uV >= BQ_V3p3_in_uV) {
		return BQ_ERR_TEMP_OUT_OF_BOUNDS; // disconnected sensor
	}
	uint64_t RTS_Ohms = (10000 * V_TSX_uV) / (BQ_V3p3_in_uV - V_TSX_uV); // in Ohms -> from datasheet
	app_status = bq_interpolate_temp_C(RTS_Ohms, temperature_C);
	if (app_status != APP_OK) {
		return app_status;
	}

	return APP_OK;

}

/*
 * returns the coulomb counter reading in uV
 */
app_status_t bq_get_cc_reading_uV(float *cc_reading_uV) {
	uint8_t buffer_cc_reading[2];
	uint16_t cc_reading_adc;
	int16_t cc_reading_adc_final; // signed value
	float uV_LSB_const = 8.44; // used in calculation

	// read upper and lower cc values
	if (bq_read(BQ_REG_CC, buffer_cc_reading, sizeof(buffer_cc_reading)) != APP_OK) {
		return BQ_ERR_I2C;
	}
	// grab adc value
	cc_reading_adc = (buffer_cc_reading[0] << 8);
	cc_reading_adc |= buffer_cc_reading[1];

	cc_reading_adc_final = (int16_t)cc_reading_adc;

	*cc_reading_uV = cc_reading_adc_final * uV_LSB_const; // calculation based on datasheet (8.3.1.1.3)

	return APP_OK;
}

/*
 * returns the status of both fets. True is ON, false is OFF (as in Charge is ON if true)
 */
app_status_t bq_get_fet_status(bool *CHG, bool *DSG) {
	uint8_t sys_ctrl_buffer;
	if (bq_read(BQ_REG_SYS_CTRL2, &sys_ctrl_buffer, sizeof(sys_ctrl_buffer)) != APP_OK) {
		return BQ_ERR_I2C;
	}
	*CHG = sys_ctrl_buffer & BQ_MASK_CHG_ON;
	*DSG = sys_ctrl_buffer & BQ_MASK_DSG_ON;
	return APP_OK;
}

/*
 * Sets Cell balancing registers
 */
app_status_t bq_set_cell_bal(bq_cell_bal_t *bq_cell_bal) {
	uint8_t buffer = 0;
	bool *cells = bq_cell_bal->cells;

	// build the cell buffer to transmit
	for (int i = 0; i < NUM_CHANNELS; i++) {
		if (cells[i]) {
			buffer |= (1 << i); // if cell is true, write a 1 to buffer at that cells location
		}
	}

	// write values and confirm
	return bq_write_and_compare(BQ_REG_CELL_BAL, &buffer, BQ_CELL_BAL_VERIFY_MASK);
}

/*
 * Either sets the discharge to on or off (by modifying the FET)
 * Read, modify, write
 */
app_status_t bq_set_dsg(bool on) {
	app_status_t status;
	uint8_t buff_sys_ctrl2;
	// read original values stored in SysCrtl2
	status = bq_read(BQ_REG_SYS_CTRL2, &buff_sys_ctrl2, sizeof(buff_sys_ctrl2));
	if (status != APP_OK) {
		return status;
	}
	// set dsg based on chosen value
	if (on) {
		buff_sys_ctrl2 |= BQ_MASK_DSG_ON; // set bit
	} else {
		buff_sys_ctrl2 &= ~(BQ_MASK_DSG_ON); // clear bit
	}

	return bq_write_and_compare(BQ_REG_SYS_CTRL2, &buff_sys_ctrl2, BQ_SYS_CTRL2_VERIFY_MASK); // write and verify
}

/*
 * Either sets charge to on or off (by modifying the FET)
 * Read, modify, write
 */
app_status_t bq_set_chg(bool on) {
	app_status_t status;
	uint8_t buff_sys_ctrl2;
	// read original values stored in SysCrtl2
	status = bq_read(BQ_REG_SYS_CTRL2, &buff_sys_ctrl2, sizeof(buff_sys_ctrl2));
	if (status != APP_OK) {
		return status;
	}
	// set chg based on chosen value
	if (on) {
		buff_sys_ctrl2 |= BQ_MASK_CHG_ON; // set bit
	} else {
		buff_sys_ctrl2 &= ~BQ_MASK_CHG_ON; // clear bit
	}

	return bq_write_and_compare(BQ_REG_SYS_CTRL2, &buff_sys_ctrl2, BQ_SYS_CTRL2_VERIFY_MASK); // write and verify
}

/*
 * clears sys_stat faults based on input
 * 1 = clear that fault
 * 0 = leave fault as is
 */
app_status_t bq_clear_sys_stat(bq_sys_stat_t *sys_stat) {
	uint8_t sys_stat_buffer = 0;
	// clear faults based on function input (writing a 1 clears the fault, writing a 0 keeps it as is
	if (sys_stat->cc_ready) {
		sys_stat_buffer |= BQ_MASK_CC_READY;
	}
	if (sys_stat->device_xready) {
		sys_stat_buffer |= BQ_MASK_DEVICE_XREADY;
	}
	if (sys_stat->ocd) {
		sys_stat_buffer |= BQ_MASK_OCD;
	}
	if (sys_stat->ov) {
		sys_stat_buffer |= BQ_MASK_OV;
	}
	if (sys_stat->overd_alert) {
		sys_stat_buffer |= BQ_MASK_OVRD_ALERT;
	}
	if (sys_stat->scd) {
		sys_stat_buffer |= BQ_MASK_SCD;
	}
	if (sys_stat->uv) {
		sys_stat_buffer |= BQ_MASK_UV;
	}

	return bq_write(BQ_REG_SYS_STAT, &sys_stat_buffer, sizeof(sys_stat_buffer));
}


