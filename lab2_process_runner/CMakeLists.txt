add_library(process_runner
  src/process_runner.cpp
)

target_include_directories(process_runner PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}/include"
)

add_executable(lab2_process_runner_test
  tools/main.cpp
)

target_link_libraries(lab2_process_runner_test PRIVATE process_runner)

find_package(Threads REQUIRED)
target_link_libraries(lab2_process_runner_test PRIVATE Threads::Threads)
