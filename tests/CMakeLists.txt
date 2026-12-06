# One Qt Test program per file; the CTest label is its level (ctest -L unit|component|integration).
# Every test runs with its own home and XDG directories, the offscreen platform, and (component and
# integration) its own private session bus: nothing a test does reaches the real session. Unit
# tests get a bus address that cannot work, so they cannot reach one either.
function(glance_test level name)
    cmake_parse_arguments(ARG "" "WRAPPER" "SOURCES;LIBRARIES" ${ARGN})
    add_executable(${name} ${ARG_SOURCES})
    target_link_libraries(${name} PRIVATE Qt6::Test ${ARG_LIBRARIES})
    target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/support ${PROJECT_SOURCE_DIR}/tests/support)
    if(level STREQUAL "unit")
        add_test(NAME ${name} COMMAND ${name})
    elseif(ARG_WRAPPER)
        # The wrapper starts its own session bus (and compositor).
        add_test(NAME ${name} COMMAND sh ${ARG_WRAPPER} $<TARGET_FILE:${name}>)
    else()
        add_test(NAME ${name} COMMAND dbus-run-session -- $<TARGET_FILE:${name}>)
    endif()
    set(home "${CMAKE_BINARY_DIR}/test-home/${name}")
    file(MAKE_DIRECTORY "${home}/runtime")
    file(CHMOD "${home}/runtime" DIRECTORY_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
    set_tests_properties(${name} PROPERTIES
        LABELS ${level}
        TIMEOUT 300
        ENVIRONMENT "HOME=${home};XDG_CONFIG_HOME=${home}/.config;XDG_DATA_HOME=${home}/.local/share;XDG_CACHE_HOME=${home}/.cache;XDG_STATE_HOME=${home}/.local/state;XDG_RUNTIME_DIR=${home}/runtime;DBUS_SESSION_BUS_ADDRESS=unix:path=/nonexistent/glance-no-session-bus;DBUS_SYSTEM_BUS_ADDRESS=unix:path=/nonexistent/glance-no-system-bus;WAYLAND_DISPLAY=;DISPLAY=;QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;LC_ALL=C.UTF-8;QT_FORCE_STDERR_LOGGING=1;GLANCE_SOURCE_DIR=${PROJECT_SOURCE_DIR};GLANCE_BINARY_DIR=${PROJECT_BINARY_DIR}")
endfunction()

add_subdirectory(unit)
add_subdirectory(component)
add_subdirectory(integration)
