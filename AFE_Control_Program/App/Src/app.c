/*
 * app.c
 *
 *  Created on: Nov 15, 2026
 *      Author: Noah Brueske
 */

#include "app.h"
#include "bms.h"

app_status_t app_init(I2C_HandleTypeDef *hi2c, UART_HandleTypeDef *hlpuart) {

	return bms_init(hi2c);

}


void app_loop(void) {
	while (1) {
		// read cell voltages, pack current, temperatures, and FET protection status
		// compare readings against limits. Open FETS if needed
		// update state of charge
		//bms_update();
		// follow handover commands from TELEM. Refuse unsafe commands
		//bms_fets();
		// update data for telem board. Latest readings, SOC, faults, FET states. Increasing counter + checksum to verify fresh data
		//telem_update();
		// handle telem commands. Check that each command is valid and allowed at current time. Report results back
		//telem_handle_commands();
		// feed the watchdog
		//feed_watchdog();
		// go to low power mode if pack is not powering AUV and nothing is pending.
		//low_power_mode()

	}
}

