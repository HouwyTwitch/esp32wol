idf_component_register(
    SRCS
        "main.c"
        "settings.c"
        "status_led.c"
        "button.c"
        "wifi_mgr.c"
        "dns_server.c"
        "tailscale.c"
        "wol.c"
        "devices.c"
        "netutil.c"
        "scanner.c"
        "monitor.c"
        "oui_table.c"
        "auth.c"
        "event_log.c"
        "web_server.c"
        "web_api.c"
    INCLUDE_DIRS "."
    REQUIRES
        nvs_flash
        esp_wifi
        esp_netif
        esp_event
        esp_timer
        esp_http_server
        esp_app_format
        app_update
        lwip
        mbedtls
        json
        esp_driver_gpio
)

# ---------------------------------------------------------------------------
# Web UI: every file in ../web is gzip-compressed at build time and embedded
# in the firmware (served with Content-Encoding: gzip).
# ---------------------------------------------------------------------------
set(WEB_SRC_DIR "${CMAKE_CURRENT_LIST_DIR}/../web")
set(WEB_FILES index.html app.js app.css favicon.svg)
set(GZIP_TOOL "${CMAKE_CURRENT_LIST_DIR}/../tools/gzip_asset.py")

foreach(web_file ${WEB_FILES})
    set(src "${WEB_SRC_DIR}/${web_file}")
    set(out "${CMAKE_CURRENT_BINARY_DIR}/${web_file}.gz")
    add_custom_command(
        OUTPUT "${out}"
        COMMAND ${python} "${GZIP_TOOL}" "${src}" "${out}"
        DEPENDS "${src}" "${GZIP_TOOL}"
        COMMENT "Compressing web/${web_file}"
        VERBATIM)
    string(MAKE_C_IDENTIFIER "${web_file}" web_id)
    add_custom_target(web_${web_id} DEPENDS "${out}")
    target_add_binary_data(${COMPONENT_TARGET} "${out}" BINARY DEPENDS web_${web_id})
endforeach()
