# The service's parts on a private session bus, with fakes for the bridge, the screen saver, the
# surface backend and (except tst_overlaywindow) the overlay window.
add_library(glance_test_support STATIC
    ${PROJECT_SOURCE_DIR}/tests/support/cardspecs.h
    ${PROJECT_SOURCE_DIR}/tests/support/fakebridge.cpp
    ${PROJECT_SOURCE_DIR}/tests/support/fakebridge.h
    ${PROJECT_SOURCE_DIR}/tests/support/fakedisplay.h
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

foreach(name adapters cameraprovider camerasprovider cardgridscreenshots cardimages cardproviders cardscreenshots cardtablescreenshots controlsbackend controlsprovider dbusadaptor displayclient filmwindow settingscontroller settingswindow updatetriggers getsh installer updater framesources glanceservice httpfetch mediabackend overlaywindow
             pictureprovider presenter screenshots videoprovider)
    glance_test(component component_${name} SOURCES tst_${name}.cpp LIBRARIES glance_test_support glance_cli)
endforeach()

# Two views more among Glance's own, which import what is not installed (the self-check).
qt_add_resources(component_overlaywindow absent_views PREFIX /qt/qml/org/bigscreen/glance
    BASE ${PROJECT_SOURCE_DIR}/tests/fixtures/views
    FILES ${PROJECT_SOURCE_DIR}/tests/fixtures/views/NoMultimedia.qml
          ${PROJECT_SOURCE_DIR}/tests/fixtures/views/UsesNoMultimedia.qml)

# The scripts of packaging/, without Qt or a session: Python's standard library and a POSIX shell. They
# install many times, each in a home of its own. test_outage_drill reads the workflows.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
foreach(name test_fits test_outage_drill test_portable_install test_systemd_unchanged)
    add_test(NAME ${name} COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/tests/portable/${name}.py)
    set_tests_properties(${name} PROPERTIES LABELS component TIMEOUT 300)
endforeach()
