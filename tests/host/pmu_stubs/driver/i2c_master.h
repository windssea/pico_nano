/* SPDX-License-Identifier: Apache-2.0 */
#pragma once
#include <stdint.h>
#include <stddef.h>
#include "esp_err.h"
enum { I2C_ADDR_BIT_LEN_7, ESP_ERR_INVALID_ARG=0x102, ESP_ERR_INVALID_SIZE=0x104,
       ESP_ERR_INVALID_RESPONSE=0x108, ESP_ERR_INVALID_CRC=0x109 };
typedef void *i2c_master_bus_handle_t;
typedef void *i2c_master_dev_handle_t;
typedef struct {
    unsigned dev_addr_length; ///< 地址长度 / Address width
    uint16_t device_address; ///< 地址 / Address
    uint32_t scl_speed_hz; ///< 总线频率 / Bus frequency
} i2c_device_config_t;
esp_err_t i2c_master_bus_reset(void *);
esp_err_t i2c_master_bus_add_device(void *,const i2c_device_config_t *,void **);
esp_err_t i2c_master_bus_rm_device(void *);
esp_err_t i2c_master_transmit_receive(void *,const uint8_t *,size_t,uint8_t *,size_t,int);
esp_err_t i2c_master_transmit(void *,const uint8_t *,size_t,int);
esp_err_t i2c_master_receive(void *,uint8_t *,size_t,int);
