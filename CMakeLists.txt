cmake_minimum_required(VERSION 3.21)

project(voltshot
    VERSION 0.1.0
    DESCRIPTION "Wayland screenshot + annotation tool for KDE Plasma"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

find_package(Qt6 6.4 REQUIRED COMPONENTS Core Gui Widgets DBus Svg)
# The annotation canvas (region blur, reshapable text, shapes, undo/redo, ...)
find_package(kImageAnnotator-Qt6 REQUIRED)

add_executable(voltshot
    src/main.cpp
    src/ScreenshotPortal.cpp
    src/SelectionOverlay.cpp
    src/OverlayController.cpp
    src/EditorWindow.cpp
    src/Installer.cpp
)

target_compile_definitions(voltshot PRIVATE
    VOLTSHOT_VERSION="${PROJECT_VERSION}")

target_link_libraries(voltshot PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::DBus
    kImageAnnotator::kImageAnnotator
)

target_compile_options(voltshot PRIVATE -Wall -Wextra)

include(GNUInstallDirs)
install(TARGETS voltshot RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
