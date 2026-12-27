set(web_dir "${CMAKE_CURRENT_LIST_DIR}/../../../web")
set(packer "${CMAKE_CURRENT_LIST_DIR}/../../../tools/pack_web.py")
set(assets "${CMAKE_CURRENT_BINARY_DIR}/web_assets.c")

idf_component_register(SRCS "server.c" "auth.c" "auth_logic.c" "api.c" "api_system.c" "${assets}"
                       INCLUDE_DIRS "include"
                       REQUIRES esp_http_server json
                       PRIV_REQUIRES board esp_app_format esp_timer mbedtls util settings events net_wifi provisioning
                                     thread_br radio_tuner diagnostics updater mqtt_bridge)

file(GLOB web_files CONFIGURE_DEPENDS "${web_dir}/*.html" "${web_dir}/*.css" "${web_dir}/*.js" "${web_dir}/*.svg")
idf_build_get_property(python PYTHON)
add_custom_command(OUTPUT "${assets}"
                   COMMAND ${python} "${packer}" "${assets}" ${web_files}
                   DEPENDS ${web_files} "${packer}"
                   VERBATIM)
set_source_files_properties("${assets}" PROPERTIES GENERATED TRUE)
