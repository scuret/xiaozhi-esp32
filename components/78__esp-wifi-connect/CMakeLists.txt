message("78/esp_wifi_connect: IDF_VERSION_MAJOR is ${IDF_VERSION_MAJOR}")

# Mini Taco: a Mini has its own Wi-Fi screen, so its build leaves out the access point, the web server, the name
# server, and the three pages of the phone setup path. Nothing of them is compiled or stored. Every other board
# builds them as before. (CONFIG_MINI_TACO is not known in the first pass, which only reads the requirements.)
set(WIFI_CONNECT_SRCS "wifi_manager.cc" "wifi_station.cc" "ssid_manager.cc")
set(WIFI_CONNECT_PAGES)
if(NOT CONFIG_MINI_TACO)
    list(APPEND WIFI_CONNECT_SRCS "wifi_configuration_ap.cc" "dns_server.cc" "wifi_config_group.cc")
    set(WIFI_CONNECT_PAGES
        "assets/wifi_configuration.html"
        "assets/wifi_configuration_done.html"
        "assets/wifi_config_group.js")
endif()

if(IDF_VERSION_MAJOR GREATER_EQUAL 6)
    # v6
    message("78/esp_wifi_connect: idf_component_register for v6 used")

    idf_component_register(
        SRCS
            ${WIFI_CONNECT_SRCS}
        INCLUDE_DIRS
            "include"
        EMBED_TXTFILES
            ${WIFI_CONNECT_PAGES}
        REQUIRES "esp_timer" "esp_http_server" "esp_wifi" "nvs_flash"
        PRIV_REQUIRES lwip
    )
else()
    # v5
    message("78/esp_wifi_connect: idf_component_register for v5 used")

    idf_component_register(
        SRCS
            ${WIFI_CONNECT_SRCS}
        INCLUDE_DIRS
            "include"
        EMBED_TXTFILES
            ${WIFI_CONNECT_PAGES}
        REQUIRES "esp_timer" "esp_http_server" "esp_wifi" "nvs_flash" "json"
        PRIV_REQUIRES lwip
    )
endif()

target_compile_features(${COMPONENT_LIB} PUBLIC cxx_std_20)
