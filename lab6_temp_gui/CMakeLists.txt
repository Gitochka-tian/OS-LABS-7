cmake_minimum_required(VERSION 3.10)

project(lab6_temp_gui CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)


# Prefer Qt6 if present, else Qt5
find_package(Qt6 QUIET COMPONENTS Widgets Network)
if (Qt6_FOUND)
    set(QT Qt6)
else()
    find_package(Qt5 REQUIRED COMPONENTS Widgets Network)
    set(QT Qt5)
endif()

add_executable(lab6_temp_gui
    src/main.cpp
    src/mainwindow.h
    src/mainwindow.cpp
    src/plotwidget.h
    src/plotwidget.cpp
)

target_link_libraries(lab6_temp_gui PRIVATE ${QT}::Widgets ${QT}::Network)

if (WIN32)
    target_compile_definitions(lab6_temp_gui PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

install(TARGETS lab6_temp_gui RUNTIME DESTINATION bin)
