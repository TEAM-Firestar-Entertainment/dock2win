cmake_minimum_required(VERSION 3.16)
project(Dock2Win VERSION 0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets Concurrent Network Sql)

add_executable(Dock2Win WIN32
    src/main.cpp
    src/metrics.h
    src/pullshade.h    src/pullshade.cpp
    src/permprompt.h   src/permprompt.cpp
    src/glow.h         src/glow.cpp
    src/zoomlayer.h    src/zoomlayer.cpp
    src/hotkey.h       src/hotkey.cpp
    src/custombuttons.h src/custombuttons.cpp
    src/notifwatch.h   src/notifwatch.cpp
    src/nativebanner.h src/nativebanner.cpp
    src/notifcenter.h  src/notifcenter.cpp
    src/settingswindow.h src/settingswindow.cpp
    src/controller.h   src/controller.cpp
    src/store.h        src/store.cpp
    src/system.h       src/system.cpp
    src/winapi.h       src/winapi.cpp
    src/theme.h        src/theme.cpp
    src/icons.h        src/icons.cpp
    src/widgets.h      src/widgets.cpp
    src/bars.h         src/bars.cpp
    src/flyouts.h      src/flyouts.cpp
    src/appsscreen.h   src/appsscreen.cpp
    src/desktop.h      src/desktop.cpp
    resources/resources.qrc
)

target_link_libraries(Dock2Win PRIVATE Qt6::Widgets Qt6::Concurrent Qt6::Network Qt6::Sql)
if(WIN32)
    target_link_libraries(Dock2Win PRIVATE dwmapi ole32 oleaut32 shell32 user32 gdi32 dxva2 version uuid)
endif()
