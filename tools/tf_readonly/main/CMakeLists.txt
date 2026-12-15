set(root "${CMAKE_CURRENT_LIST_DIR}/../../../components")
idf_component_register(SRCS "probe.c" "$ENV{IDF_PATH}/components/esp_mm/esp_cache_msync.c" "$ENV{IDF_PATH}/components/hal/cache_hal.c" "$ENV{IDF_PATH}/components/hal/mmu_hal.c" "${root}/pn_storage/pn_identity.c"
    INCLUDE_DIRS "." "${root}/pn_core/include" "${root}/pn_storage/include"
    REQUIRES esp_mm sdmmc esp_driver_sdmmc esp_driver_usb_serial_jtag esp_driver_sd_intf)
target_link_options(${COMPONENT_LIB} INTERFACE "-Wl,-u,esp_cache_get_alignment,--wrap=sd_host_slot_do_transaction")
