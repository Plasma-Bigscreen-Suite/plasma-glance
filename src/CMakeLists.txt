# Logic without GUI or I/O.
add_library(glance_core STATIC
    core/engine.cpp
    core/experiences.cpp
    core/geometry.cpp
    core/mjpeg.cpp
    core/protocol.cpp
    core/request.cpp
    core/settings.cpp
    core/sourceplan.cpp
    core/transition.cpp
    core/urls.cpp
)
target_include_directories(glance_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/core)
target_link_libraries(glance_core PUBLIC Qt6::Core)

# The command line and link parser.
add_library(glance_cli STATIC cli/command.cpp)
target_include_directories(glance_cli PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/cli)
target_link_libraries(glance_cli PUBLIC Qt6::Core)
