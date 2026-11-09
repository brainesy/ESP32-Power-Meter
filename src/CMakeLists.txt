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
  REQUIRES bt mbedtls nvs_flash esp_timer driver esp_lcd
)
