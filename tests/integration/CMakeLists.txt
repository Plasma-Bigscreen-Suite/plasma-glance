# The real binaries (plasma-glance-service, plasma-glance) as child processes on the test's private
# bus, with the fake bridge and the fake screen saver in the test process.
glance_test(integration integration_flow SOURCES tst_flow.cpp ${PROJECT_SOURCE_DIR}/tests/support/serviceprocess.h
            LIBRARIES glance_test_support)
add_dependencies(integration_flow plasma-glance plasma-glance-service)

glance_test(integration integration_card_flow SOURCES tst_card_flow.cpp
            ${PROJECT_SOURCE_DIR}/tests/support/serviceprocess.h
            LIBRARIES glance_test_support)
add_dependencies(integration_card_flow plasma-glance-service)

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
