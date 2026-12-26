# Register every subdirectory of src/ as a source dir so tasks can add modules
# without touching this file.
file(GLOB _subdirs LIST_DIRECTORIES true RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/*)
set(_src_dirs ".")
foreach(_d ${_subdirs})
  if(IS_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/${_d})
    list(APPEND _src_dirs ${_d})
  endif()
endforeach()

idf_component_register(
  SRC_DIRS ${_src_dirs}
  INCLUDE_DIRS "."
  REQUIRES bt mbedtls nvs_flash esp_timer esp_pm driver esp_lcd esp_driver_spi esp_driver_i2c esp_driver_ledc esp_driver_gpio esp_driver_usb_serial_jtag
          lvgl__lvgl espressif__esp_lcd_gc9a01 espressif__esp_lcd_touch espressif__esp_lcd_touch_cst816s espressif__esp_lcd_touch_gt911
          espressif__esp_lcd_sh8601 espressif__esp_lcd_touch_ft5x06
)
