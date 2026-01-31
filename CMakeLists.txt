cmake_minimum_required(VERSION 3.16)
project(os_labs CXX)

set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
if(CMAKE_CONFIGURATION_TYPES)
  foreach(cfg ${CMAKE_CONFIGURATION_TYPES})
    string(TOUPPER "${cfg}" cfg_u)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_${cfg_u} "${CMAKE_BINARY_DIR}/bin")
  endforeach()
endif()

if(WIN32)
  add_compile_definitions(WIN32_LEAN_AND_MEAN NOMINMAX)
endif()

add_subdirectory(lab1_hello)
add_subdirectory(lab2_process_runner)

add_subdirectory(lab3_counter)

add_subdirectory(lab4_temp_serial)

add_subdirectory(lab5_temp_http)

add_subdirectory(lab6_temp_gui)
