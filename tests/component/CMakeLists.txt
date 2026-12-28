# The service's parts on a private session bus, with fakes for the bridge, the screen saver, the
# surface backend and (except tst_overlaywindow) the overlay window.
add_library(glance_test_support STATIC
    ${PROJECT_SOURCE_DIR}/tests/support/cardspecs.h
    ${PROJECT_SOURCE_DIR}/tests/support/fakebridge.cpp
    ${PROJECT_SOURCE_DIR}/tests/support/fakebridge.h
    ${PROJECT_SOURCE_DIR}/tests/support/fakehttpserver.h
    ${PROJECT_SOURCE_DIR}/tests/support/fakemedia.h
    ${PROJECT_SOURCE_DIR}/tests/support/fakeplayers.h
    ${PROJECT_SOURCE_DIR}/tests/support/fakes.h
    ${PROJECT_SOURCE_DIR}/tests/support/fakescreensaver.h
    ${PROJECT_SOURCE_DIR}/tests/support/fakesystemd.h
    ${PROJECT_SOURCE_DIR}/tests/support/harness.h
    ${PROJECT_SOURCE_DIR}/tests/support/seq.h
    ${PROJECT_SOURCE_DIR}/tests/support/stubhome.h)
target_include_directories(glance_test_support PUBLIC ${PROJECT_SOURCE_DIR}/tests/support)
target_link_libraries(glance_test_support PUBLIC glance_service_lib Qt6::Test)

foreach(name adapters cameraprovider camerasprovider cardgridscreenshots cardimages cardproviders cardscreenshots cardtablescreenshots controlsbackend controlsprovider dbusadaptor settingscontroller settingswindow updatetriggers getsh installer updater framesources glanceservice httpfetch mediabackend overlaywindow
             pictureprovider presenter screenshots videoprovider)
    glance_test(component component_${name} SOURCES tst_${name}.cpp LIBRARIES glance_test_support glance_cli)
endforeach()
