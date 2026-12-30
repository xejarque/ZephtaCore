# ZephtaCore host unit test additions, included from tests/CMakeLists.txt via the # ZTC: seam.

# The MQTT publisher and the observer's `set mqtt.iata`.
set(ZTC_C_EXTRACT "${CMAKE_CURRENT_LIST_DIR}/support/ztc_extract_c.py")
set(ZTC_MQTT_PUBLISHER "${PRODUCTION}/adapters/mqtt/ZephyrMQTTPublisher.c")
set(ZTC_OBSERVER "${PRODUCTION}/app/ObserverMesh.cpp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${ZTC_C_EXTRACT}" "${ZTC_MQTT_PUBLISHER}" "${ZTC_OBSERVER}" "${PRODUCTION}/adapters/ota/wifi_ota.c")
execute_process(COMMAND "${Python3_EXECUTABLE}" "${ZTC_C_EXTRACT}"
  "${ZTC_MQTT_PUBLISHER}" "${CMAKE_CURRENT_BINARY_DIR}/ztc_mqtt_publisher.inc" COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${Python3_EXECUTABLE}" "${ZTC_C_EXTRACT}"
  "${ZTC_OBSERVER}" "${CMAKE_CURRENT_BINARY_DIR}/ztc_observer_topics.inc" "ObserverMesh::buildTopics"
  COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${Python3_EXECUTABLE}" "${ZTC_C_EXTRACT}"
  "${ZTC_OBSERVER}" "${CMAKE_CURRENT_BINARY_DIR}/ztc_observer_iata.inc" --between
  "} else if ((val = find_val(rest, \"mqtt.iata\"))" "} else if ((val = find_val(rest, \"lat\"))"
  COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${Python3_EXECUTABLE}" "${ZTC_C_EXTRACT}"
  "${PRODUCTION}/adapters/ota/wifi_ota.c" "${CMAKE_CURRENT_BINARY_DIR}/ztc_ota_identity.inc" --between
  "/* Prepare identity strings" "snprintf(home_html" COMMAND_ERROR_IS_FATAL ANY)

set(ZTC_SYNC_OPS "${PRODUCTION}/adapters/radio/radio_ops_sx126x.cpp")
set(ZTC_SYNC_EXTRACT "${CMAKE_CURRENT_LIST_DIR}/support/ztc_extract_sync.py")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${ZTC_SYNC_OPS}" "${ZTC_SYNC_EXTRACT}")
execute_process(COMMAND "${Python3_EXECUTABLE}" "${ZTC_SYNC_EXTRACT}"
  "${SX126X_PATCH}" "${ZTC_SYNC_OPS}" "${CMAKE_CURRENT_BINARY_DIR}/ztc_sx_sync.inc"
  COMMAND_ERROR_IS_FATAL ANY)

set(ZTC_SX_HAL_EXTRACT "${CMAKE_CURRENT_LIST_DIR}/support/ztc_extract_sx_hal.py")
set(ZTC_LORA_RADIO_PATCH "${PRODUCTION}/patches/zephyr/0021-lora-radio-hooks.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${ZTC_SX_HAL_EXTRACT}" "${ZTC_LORA_RADIO_PATCH}")
execute_process(COMMAND "${Python3_EXECUTABLE}" "${ZTC_SX_HAL_EXTRACT}"
  "${SX126X_PATCH}" "${ZTC_LORA_RADIO_PATCH}" "${CMAKE_CURRENT_BINARY_DIR}/ztc_sx_hal.inc"
  COMMAND_ERROR_IS_FATAL ANY)

set(ZTC_ROLES_EXTRACT "${CMAKE_CURRENT_LIST_DIR}/support/ztc_extract_roles.py")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${ZTC_ROLES_EXTRACT}" "${PRODUCTION}/app/RepeaterMesh.cpp" "${PRODUCTION}/app/RepeaterRoom.cpp"
  "${PRODUCTION}/app/RoomServerMesh.cpp" "${PRODUCTION}/app/SensorMesh.cpp"
  "${PRODUCTION}/helpers/CommonCLI.cpp" "${PRODUCTION}/src/main_sensor.cpp")
execute_process(COMMAND "${Python3_EXECUTABLE}" "${ZTC_ROLES_EXTRACT}"
  "${PRODUCTION}" "${CMAKE_CURRENT_BINARY_DIR}" COMMAND_ERROR_IS_FATAL ANY)

target_sources(zephcore_unit PRIVATE
  unit/ztc_sx_hal_tests.cpp
  unit/ztc_room_tests.cpp
  unit/ztc_sensor_tests.cpp
  unit/ztc_sx_sync_tests.cpp
  unit/foreign_relay_tests.cpp
  unit/meshtastic_tests.cpp
  unit/ztc_neighbour_tests.cpp
  unit/ping_tests.cpp
  unit/fw_tests.cpp
  unit/rxstats_tests.cpp
  unit/zcommand_tests.cpp
  unit/zinfo_tests.cpp
  unit/cli_parse_tests.cpp
  unit/cli_reply_tests.cpp
  unit/uidash_tests.cpp
  unit/rescue_tests.cpp
  unit/region_pages_tests.cpp
  unit/vroom_tests.cpp
  unit/ztc_ble_link_tests.cpp
  unit/ztc_ble_passkey_tests.cpp
  unit/ztc_chat_tests.cpp
  unit/ztc_cli_line_tests.cpp
  unit/ztc_cli_replay_tests.cpp
  unit/ztc_dispatcher_tests.cpp
  unit/ztc_lora_timing_tests.cpp
  unit/ztc_lr_sync_tests.cpp
  unit/ztc_lr_gate_tests.cpp
  unit/ztc_mqtt_tests.cpp
  support/ztc_mqtt_publisher.c
  unit/ztc_mt_contact_key_tests.cpp
  unit/ztc_policy_tests.cpp
  unit/ztc_prefs_json_tests.cpp
  unit/ztc_radio_tests.cpp
  unit/ztc_timesync_tests.cpp
  unit/ztc_bbs_tests.cpp
  unit/ztc_advert_default_tests.cpp
  unit/ztc_vsx_tests.cpp
  unit/ztc_settings_store_tests.cpp
  ${PRODUCTION}/adapters/datastore/SettingsStore.c
  ${PRODUCTION}/helpers/cli_parse.cpp
  ${PRODUCTION}/helpers/meshtastic/MtWire.cpp
  ${PRODUCTION}/helpers/meshtastic/MtBridge.cpp
  ${PRODUCTION}/helpers/meshtastic/MtTrace.cpp
  ${PRODUCTION}/helpers/meshtastic/MtPki.cpp
  ${PRODUCTION}/helpers/meshtastic/MtConfig.cpp
  ${PRODUCTION}/helpers/bbs/BbsStore.cpp
  ${PRODUCTION}/helpers/bbs/BbsEngine.cpp
  ${PRODUCTION}/helpers/bbs/BbsChess.cpp
  ${PRODUCTION}/helpers/bbs/BbsCheckers.cpp
  ${PRODUCTION}/helpers/bbs/BbsDoors.cpp
  ${PRODUCTION}/helpers/bbs/BbsFeeds.cpp
  ${PRODUCTION}/helpers/bbs/BbsMedia.cpp
)

target_compile_definitions(zephcore_unit PRIVATE
  CONFIG_ZEPHCORE_ROLE_SENSOR=1
  CONFIG_ZEPHTACORE_MESHTASTIC=1
  CONFIG_ZEPHTACORE_FOREIGN_TAIL_SLOTS=4
  CONFIG_ZEPHCORE_AUTO_SHUTDOWN_MILLIVOLTS=3200
  CONFIG_ZEPHCORE_REPEATER_ROOM=1
  CONFIG_ZEPHCORE_REPEATER_BBS=1
  CONFIG_ZEPHCORE_REPEATER_BBS_MEDIA=1
  CONFIG_ZEPHCORE_REPEATER_BBS_FEEDS=1
)

target_include_directories(zephcore_unit PRIVATE
  ${PRODUCTION}/helpers/meshtastic
  ${PRODUCTION}/helpers/ui
  ${PRODUCTION}/adapters/datastore
  ${PRODUCTION}/adapters/mqtt
)

# Contact chunk conversion on the pinned LittleFS.
if(TARGET zephcore_fs_unit)
  target_sources(zephcore_fs_unit PRIVATE
    unit/ztc_channel_file_tests.cpp
    unit/ztc_contact_chunks_tests.cpp
    ${PRODUCTION}/adapters/datastore/ChannelFile.c
    ${PRODUCTION}/adapters/datastore/ContactChunks.c
  )
endif()

set(ZTC_LR_DRIVER "${PRODUCTION}/patches/zephyr-new/drivers/lora/lr11xx/lr11xx_lora.c")
set(ZTC_LR_EXTRACT "${CMAKE_CURRENT_LIST_DIR}/support/ztc_extract_lr_tx.py")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${ZTC_LR_DRIVER}" "${ZTC_LR_EXTRACT}")
execute_process(COMMAND "${Python3_EXECUTABLE}" "${ZTC_LR_EXTRACT}"
  "${ZTC_LR_DRIVER}" "${CMAKE_CURRENT_BINARY_DIR}/ztc_lr_tx.inc" COMMAND_ERROR_IS_FATAL ANY)
target_sources(zephcore_unit PRIVATE support/ztc_lr_irq_bus.c support/ztc_lr_bus.c unit/ztc_lr_tx_tests.cpp)

set(ZTC_LR_RX_EXTRACT "${CMAKE_CURRENT_LIST_DIR}/support/ztc_extract_lr_rx.py")
set(ZTC_LR20_DRIVER "${PRODUCTION}/patches/zephyr-new/drivers/lora/lr20xx/lr20xx_lora.c")
set(ZTC_RADIO_ADAPTER "${PRODUCTION}/adapters/radio/LoRaRadio.cpp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${ZTC_LR_RX_EXTRACT}" "${ZTC_LR20_DRIVER}" "${ZTC_RADIO_ADAPTER}")
execute_process(COMMAND "${Python3_EXECUTABLE}" "${ZTC_LR_RX_EXTRACT}" "${ZTC_LR_DRIVER}" "${ZTC_LR20_DRIVER}"
  "${SX126X_PATCH}" "${ZTC_RADIO_ADAPTER}" "${CMAKE_CURRENT_BINARY_DIR}" COMMAND_ERROR_IS_FATAL ANY)
target_sources(zephcore_unit PRIVATE unit/ztc_lr_rx_tests.cpp)

# Functions of the KISS modem and the OTA paths.
set(ZTC_C_EXTRACT "${CMAKE_CURRENT_LIST_DIR}/support/ztc_extract_c.py")
set(ZTC_KISS_MODEM "${PRODUCTION}/src/main_kiss_modem.cpp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${ZTC_C_EXTRACT}" "${ZTC_KISS_MODEM}")
execute_process(COMMAND "${Python3_EXECUTABLE}" "${ZTC_C_EXTRACT}"
  "${ZTC_KISS_MODEM}" "${CMAKE_CURRENT_BINARY_DIR}/ztc_kiss_tx_power.inc" on_set_tx_power
  COMMAND_ERROR_IS_FATAL ANY)
set(ZTC_BLE_OTA "${PRODUCTION}/adapters/ota/ble_ota.c")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${ZTC_BLE_OTA}")
execute_process(COMMAND "${Python3_EXECUTABLE}" "${ZTC_C_EXTRACT}"
  "${ZTC_BLE_OTA}" "${CMAKE_CURRENT_BINARY_DIR}/ztc_ble_ota.inc" img_event_cb COMMAND_ERROR_IS_FATAL ANY)
set(ZTC_WIFI_OTA "${PRODUCTION}/adapters/ota/wifi_ota.c")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${ZTC_WIFI_OTA}")
execute_process(COMMAND "${Python3_EXECUTABLE}" "${ZTC_C_EXTRACT}"
  "${ZTC_WIFI_OTA}" "${CMAKE_CURRENT_BINARY_DIR}/ztc_wifi_ota.inc" upload_handler COMMAND_ERROR_IS_FATAL ANY)
target_sources(zephcore_unit PRIVATE
  unit/ztc_kiss_tests.cpp
  unit/ztc_ota_tests.cpp
  support/ztc_ble_ota.c
  support/ztc_wifi_ota.c)

execute_process(COMMAND "${Python3_EXECUTABLE}" "${ZTC_C_EXTRACT}"
  "${ZTC_LR20_DRIVER}" "${CMAKE_CURRENT_BINARY_DIR}/ztc_lr20_power.inc"
  --between "#define LR20XX_HF_BAND_THRESHOLD_HZ" "static inline lr20xx_radio_common_rx_path_t"
  COMMAND_ERROR_IS_FATAL ANY)
target_sources(zephcore_unit PRIVATE unit/ztc_lr20_power_tests.cpp)
