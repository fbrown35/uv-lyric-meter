idf_component_register(SRCS "app_settings.c" "boot_report.c" INCLUDE_DIRS "include"
                       REQUIRES esp_common PRIV_REQUIRES espcoredump esp_system nvs_flash esp_driver_usb_serial_jtag espressif__cjson)
