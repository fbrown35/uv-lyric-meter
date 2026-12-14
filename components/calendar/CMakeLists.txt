idf_component_register(SRCS "ical_day.c" "calendar_service.c" INCLUDE_DIRS "include"
                       PRIV_REQUIRES app_settings net esp_http_client mbedtls)
