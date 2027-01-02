# The real binaries (plasma-glance-service, plasma-glance) as child processes on the test's private
# bus, with the fake bridge and the fake screen saver in the test process.
glance_test(integration integration_flow SOURCES tst_flow.cpp ${PROJECT_SOURCE_DIR}/tests/support/serviceprocess.h
            LIBRARIES glance_test_support)
add_dependencies(integration_flow plasma-glance plasma-glance-service)

glance_test(integration integration_card_flow SOURCES tst_card_flow.cpp
            ${PROJECT_SOURCE_DIR}/tests/support/serviceprocess.h
            LIBRARIES glance_test_support)
add_dependencies(integration_card_flow plasma-glance-service)

# The real service while a film player has the display, with a fake display service in the test process.
glance_test(integration integration_film_flow SOURCES tst_film_flow.cpp
            ${PROJECT_SOURCE_DIR}/tests/support/serviceprocess.h
            LIBRARIES glance_test_support)
add_dependencies(integration_film_flow plasma-glance-service)

# The look of a card inside a film against the same card in a window under a private, headless KWin, both
# drawn with OpenGL as on a television (the other tests use Qt Quick's software renderer): at a scale of 1
# and at the one of a 4K television.
add_executable(integration_film_look tst_film_look.cpp)
target_link_libraries(integration_film_look PRIVATE Qt6::Test glance_test_support)
add_dependencies(integration_film_look plasma-glance-service)
get_test_property(integration_film_flow ENVIRONMENT film_environment)
foreach(scale 1 2.25)
    add_test(NAME integration_film_look_${scale} COMMAND sh ${PROJECT_SOURCE_DIR}/tests/support/with-kwin.sh
             env -u QT_QUICK_BACKEND LIBGL_ALWAYS_SOFTWARE=1 QT_SCALE_FACTOR=${scale}
             $<TARGET_FILE:integration_film_look>)
    set_tests_properties(integration_film_look_${scale} PROPERTIES
        LABELS integration TIMEOUT 300 SKIP_RETURN_CODE 77 ENVIRONMENT "${film_environment}")
endforeach()

# The layer-shell adapter under a private, headless KWin. Skipped (77) where KWin is not installed;
# CI sets GLANCE_NO_KWIN_EXIT=1 so that a missing compositor fails there instead.
glance_test(integration integration_layershell SOURCES tst_layershell.cpp
            ${PROJECT_SOURCE_DIR}/tests/support/serviceprocess.h
            LIBRARIES glance_test_support LayerShellQt::Interface
            WRAPPER ${PROJECT_SOURCE_DIR}/tests/support/with-kwin.sh)
add_dependencies(integration_layershell plasma-glance plasma-glance-service)
set_tests_properties(integration_layershell PROPERTIES SKIP_RETURN_CODE 77)

# The real updater with the real get.sh and install.sh against stubs in a throw-away home.
glance_test(integration integration_update_flow SOURCES tst_update_flow.cpp
            ${PROJECT_SOURCE_DIR}/tests/support/serviceprocess.h ${PROJECT_SOURCE_DIR}/tests/support/stubhome.h
            LIBRARIES glance_test_support)
add_dependencies(integration_update_flow plasma-glance)
