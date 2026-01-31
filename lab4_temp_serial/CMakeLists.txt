add_library(lab4_serial
  src/serial_port.cpp
)
target_include_directories(lab4_serial PUBLIC include)

add_executable(lab4_temp_logger
  src/temp_logger.cpp
)
target_link_libraries(lab4_temp_logger PRIVATE lab4_serial)

add_executable(lab4_temp_sensor_sim
  tools/temp_sensor_sim.cpp
)
target_link_libraries(lab4_temp_sensor_sim PRIVATE lab4_serial)

find_package(Threads REQUIRED)
target_link_libraries(lab4_temp_logger PRIVATE Threads::Threads)
target_link_libraries(lab4_temp_sensor_sim PRIVATE Threads::Threads)

if(UNIX AND NOT APPLE)
  target_link_libraries(lab4_temp_logger PRIVATE rt)
  target_link_libraries(lab4_temp_sensor_sim PRIVATE rt)
endif()
