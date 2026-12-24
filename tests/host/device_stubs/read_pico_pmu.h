#pragma once
#include "esp_err.h"
#include <stdbool.h>
esp_err_t read_pico_pmu_vcom_get(int *);void read_pico_pmu_drain_events(void);esp_err_t read_pico_pmu_report_ready(void);bool read_pico_pmu_take_key_short(void);
#include <stdint.h>
/* 电量快照的主机替身，只含书架用到的字段。/ Host stand-in for the battery snapshot, with only the fields the shelf uses. */
#define PMU_STATUS_BATTERY_VALID 1u
#define PMU_STATUS_EVENT_PENDING (1u<<8)
#define PMU_STATUS_CW_INT_ASSERTED (1u<<13)
enum {PMU_PWR_RUNNING=3,PMU_EVT_KEY_DOWN=1,PMU_EVT_KEY_UP=2,PMU_EVT_KEY_SHORT=3};
typedef struct {
    bool present,identity_ok,event_ok; ///< 快照有效性 / Snapshot validity
    uint32_t flags,boot_id; ///< 状态与会话 / Status and session
    uint16_t soc_permille,generation; ///< 电量与代次 / Capacity and generation
    uint8_t power_state,pending_events; ///< 电源状态与队列长度 / Power state and queue size
    esp_err_t last_err; ///< 上次错误 / Last error
    struct {uint8_t type;} event; ///< 队首 / Queue head
    uint16_t qb_soc;uint8_t qb_flags;uint32_t unix_sec;uint8_t time_synced;bool time_ok;uint8_t key_state;bool status_ok;uint8_t charge_state;} pmu_snapshot_t;
#define PMU_CMD_TIME_GET 0x0007
#define PMU_CHARGE_CHARGING 2
esp_err_t read_pico_pmu_cmd(uint16_t code,const uint8_t *payload,uint8_t plen);
bool read_pico_pmu_ready(void);esp_err_t read_pico_pmu_poll(void);const pmu_snapshot_t *read_pico_pmu_get(void);
bool read_pico_pmu_take_key_wakeup(void);

#define PMU_CMD_TIME_SYNC 0x0005
