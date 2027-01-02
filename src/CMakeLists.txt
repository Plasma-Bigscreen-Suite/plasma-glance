# Logic without GUI or I/O.
add_library(glance_core STATIC
    core/buildrecord.cpp
    core/engine.cpp
    core/events.cpp
    core/experiences.cpp
    core/film.cpp
    core/card.cpp
    core/cards.cpp
    core/controls.cpp
    core/geometry.cpp
    core/mjpeg.cpp
    core/protocol.cpp
    core/request.cpp
    core/settings.cpp
    core/sourceplan.cpp
    core/suiteservice.cpp
    core/transition.cpp
    core/update.cpp
    core/urls.cpp
)
target_include_directories(glance_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/core)
target_link_libraries(glance_core PUBLIC Qt6::Core)

# The command line and link parser.
add_library(glance_cli STATIC cli/command.cpp cli/client.cpp cli/updater.cpp)
target_include_directories(glance_cli PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/cli)
target_link_libraries(glance_cli PUBLIC glance_core Qt6::Core Qt6::DBus)

# The service: D-Bus endpoint, window, network and system adapters.
add_library(glance_service_lib STATIC
    service/bridgeclient.cpp
    service/cardfit.cpp
    service/cardimages.cpp
    service/controlsbackend.cpp
    service/dbusadaptor.cpp
    service/displayclient.cpp
    service/filmrenderer.cpp
    service/filmwindow.cpp
    service/glanceservice.cpp
    service/iconimages.cpp
    service/layershellsurface.cpp
    service/lockmonitor.cpp
    service/logging.cpp
    service/media/framesource.h
    service/media/hlssource.cpp
    service/media/httpfetch.cpp
    service/media/mediabackend.cpp
    service/media/mjpegsource.cpp
    service/media/snapshotsource.cpp
    service/overlaywindow.cpp
    service/presenter.cpp
    service/provider.cpp
    service/providers/cameraprovider.cpp
    service/providers/camerasprovider.cpp
    service/providers/cardprovider.cpp
    service/providers/controlsprovider.cpp
    service/providers/pictureprovider.cpp
    service/providers/textprovider.cpp
    service/providers/timerprovider.cpp
    service/providers/videoprovider.cpp
    service/providers/weatherprovider.cpp
    service/settingscontroller.cpp
    service/settingsstore.cpp
    service/settingswindow.cpp
    service/surface.cpp
    service/unixsignals.cpp
    service/updatetimer.cpp
    service/updatetriggers.cpp
    service/updateunits.cpp
)
target_include_directories(glance_service_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/service)
target_link_libraries(glance_service_lib PUBLIC
    glance_core glance_views glance_viewsplugin
    Qt6::Gui Qt6::Quick Qt6::Qml Qt6::DBus Qt6::Network Qt6::Multimedia LayerShellQt::Interface)

# The dashboard experience needs Qt WebEngine; it is off by default and not built in CI.
if(GLANCE_WEBENGINE)
    target_sources(glance_service_lib PRIVATE service/providers/dashboardprovider.cpp)
    target_compile_definitions(glance_service_lib PUBLIC GLANCE_HAS_WEBENGINE)
    target_link_libraries(glance_service_lib PUBLIC Qt6::WebEngineQuick)
endif()

add_executable(plasma-glance-service service/main.cpp)
target_link_libraries(plasma-glance-service PRIVATE glance_service_lib)
set_target_properties(plasma-glance-service PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/bin)

add_executable(plasma-glance cli/main.cpp)
target_link_libraries(plasma-glance PRIVATE glance_cli)
set_target_properties(plasma-glance PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/bin)
