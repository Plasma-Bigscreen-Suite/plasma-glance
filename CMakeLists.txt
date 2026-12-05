cmake_minimum_required(VERSION 3.25)

project(plasma-glance LANGUAGES CXX)

set(GLANCE_VERSION "0.0.0-dev" CACHE STRING "Release version stamped into the binaries")
option(GLANCE_WEBENGINE "Build the dashboard experience with Qt WebEngine (unverified)" OFF)
option(GLANCE_COVERAGE "Instrument the build for gcov" OFF)
option(BUILD_TESTING "Build the tests" ON)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Quick DBus Network Multimedia)
find_package(LayerShellQt 6.0 REQUIRED)
if(GLANCE_WEBENGINE)
    find_package(Qt6 6.8 REQUIRED COMPONENTS WebEngineQuick)
endif()

# Our own code is warning-free; Qt's generated sources are compiled with the same flags.
add_compile_options(-Wall -Wextra -Werror)
add_compile_definitions(QT_NO_CAST_FROM_ASCII QT_NO_KEYWORDS GLANCE_VERSION="${GLANCE_VERSION}")
if(GLANCE_COVERAGE)
    add_compile_options(--coverage -O0 -g)
    add_link_options(--coverage)
endif()

add_subdirectory(src)

if(BUILD_TESTING)
    enable_testing()
    find_package(Qt6 REQUIRED COMPONENTS Test)
    add_subdirectory(tests)
endif()

include(GNUInstallDirs)
install(PROGRAMS packaging/update.sh DESTINATION ${CMAKE_INSTALL_DATADIR}/plasma-glance)
install(FILES packaging/get.sh packaging/install.sh DESTINATION ${CMAKE_INSTALL_DATADIR}/plasma-glance)
install(DIRECTORY packaging/systemd packaging/dbus packaging/applications
        DESTINATION ${CMAKE_INSTALL_DATADIR}/plasma-glance)
