cmake_minimum_required(VERSION 3.21)
project(OlfactionBleDebug VERSION 1.3.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

find_package(Qt6 REQUIRED COMPONENTS Widgets Bluetooth SerialPort Charts Network)

if(WIN32)
    enable_language(RC)
endif()

qt_add_executable(OlfactionBleDebug MANUAL_FINALIZATION
    src/main.cpp
    src/MainWindow.h
    src/MainWindow.cpp
    src/BleClient.h
    src/BleClient.cpp
    src/SerialClient.h
    src/SerialClient.cpp
    src/MonitorPage.h
    src/MonitorPage.cpp
    src/WiFiPage.h
    src/WiFiPage.cpp
    src/DatasetClient.h
    src/DatasetClient.cpp
    src/DatasetPage.h
    src/DatasetPage.cpp
    src/ModernCombo.h
    src/ModernCombo.cpp
    src/charts/ChartTheme.h
    src/charts/ChartTheme.cpp
    src/charts/ChartStyle.h
    src/charts/ChartUtils.h
    src/charts/ChannelPlot.h
    src/charts/ChannelPlot.cpp
    resources.qrc
    app.rc
)

target_link_libraries(OlfactionBleDebug PRIVATE
    Qt6::Widgets
    Qt6::Bluetooth
    Qt6::SerialPort
    Qt6::Charts
    Qt6::Network
)

if(WIN32)
    target_link_libraries(OlfactionBleDebug PRIVATE dwmapi)
endif()

set_target_properties(OlfactionBleDebug PROPERTIES
    WIN32_EXECUTABLE ON
    OUTPUT_NAME "OlfactionBleDebug"
)

qt_finalize_executable(OlfactionBleDebug)




