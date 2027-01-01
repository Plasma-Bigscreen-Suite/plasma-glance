cmake_minimum_required(VERSION 3.25)

project(plasma-glance LANGUAGES CXX)

# A release source tarball carries the stamped version in a top-level VERSION file.
set(_glance_default_version "0.0.0-dev")
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION")
    file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" _glance_default_version LIMIT_COUNT 1)
endif()
set(GLANCE_VERSION "${_glance_default_version}" CACHE STRING "Release version stamped into the binaries")
option(GLANCE_WERROR "Treat warnings as errors (CI and development)" OFF)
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

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Quick Qml QuickControls2 DBus Network Multimedia)
find_package(LayerShellQt 6.0 REQUIRED)
qt_standard_project_setup(REQUIRES 6.8)
if(GLANCE_WEBENGINE)
    find_package(Qt6 6.8 REQUIRED COMPONENTS WebEngineQuick)
endif()

# Our own code is warning-free. -Werror is for CI and development only: a television building a
# release from source with a newer compiler or Qt must not fail on a new warning.
add_compile_options(-Wall -Wextra)
if(GLANCE_WERROR)
    add_compile_options(-Werror)
endif()
add_compile_definitions(QT_NO_CAST_FROM_ASCII QT_NO_KEYWORDS GLANCE_VERSION="${GLANCE_VERSION}")
if(GLANCE_COVERAGE)
    # Pictures are decoded on pool threads; without atomic counters gcov can report negative hits.
    add_compile_options(--coverage -O0 -g -fprofile-update=atomic)
    add_link_options(--coverage)
endif()

add_subdirectory(qml)
add_subdirectory(src)

# A release: both binaries in bin/, the installer, its templates and what it was built against in
# share/plasma-glance/.
install(TARGETS plasma-glance plasma-glance-service RUNTIME DESTINATION bin)
configure_file(packaging/BUILD-INFO.in "${PROJECT_BINARY_DIR}/BUILD-INFO" @ONLY)
install(FILES "${PROJECT_BINARY_DIR}/BUILD-INFO" DESTINATION share/plasma-glance)
install(PROGRAMS packaging/install.sh packaging/get.sh DESTINATION share/plasma-glance)
install(FILES packaging/fits.awk packaging/services.json.in packaging/capabilities.toml
    packaging/requirements.json DESTINATION share/plasma-glance)
install(DIRECTORY packaging/systemd packaging/dbus packaging/applications DESTINATION share/plasma-glance)

if(BUILD_TESTING)
    enable_testing()
    find_package(Qt6 REQUIRED COMPONENTS Test)
    add_subdirectory(tests)
endif()
