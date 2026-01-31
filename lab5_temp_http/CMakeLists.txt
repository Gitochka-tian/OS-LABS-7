add_executable(lab5_temp_http
  src/main.cpp
  src/http_server.cpp
  src/db.cpp
)

target_include_directories(lab5_temp_http PRIVATE src)

find_package(Threads REQUIRED)
target_link_libraries(lab5_temp_http PRIVATE Threads::Threads)

find_package(SQLite3 REQUIRED)
target_link_libraries(lab5_temp_http PRIVATE SQLite::SQLite3)

if (WIN32)
  target_compile_definitions(lab5_temp_http PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
