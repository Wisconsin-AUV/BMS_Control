/*
 * app_status.h
 *
 *  Created on: Nov 15, 2026
 *      Author: Noah
 */

#ifndef INC_APP_STATUS_H_
#define INC_APP_STATUS_H_

typedef enum {
	APP_OK = 0,
	// bq69200 (0x10 - 0x1F)
	BQ_ERR_I2C = 0x10,
	BQ_ERR_VERIFY_REG_VAL = 0x11,
	BQ_ERR_UV_CALC = 0x12,
	BQ_ERR_OV_CALC = 0x13,
	BQ_ERR_TEMP_OUT_OF_BOUNDS = 0x14,
	// telem_link (0x20 - 0x2F)
	// hotswap (0x30 - 0x3F)
	// bms (0x40 - 0x4F)
	BMS_ERR_CC_NR = 0x40,
	BMS_ERR_FET_SWAP = 0x42
} app_status_t;


#endif /* INC_APP_STATUS_H_ */
