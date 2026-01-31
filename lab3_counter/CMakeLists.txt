add_executable(lab3_counter
  src/main.cpp
)

find_package(Threads REQUIRED)
target_link_libraries(lab3_counter PRIVATE Threads::Threads)

if(UNIX AND NOT APPLE)
  target_link_libraries(lab3_counter PRIVATE rt)
endif()
