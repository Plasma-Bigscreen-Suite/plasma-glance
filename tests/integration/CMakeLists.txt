# The real binaries (plasma-glance-service, plasma-glance) as child processes on the test's private
# bus, with the fake bridge and the fake screen saver in the test process.
glance_test(integration integration_flow SOURCES tst_flow.cpp ${PROJECT_SOURCE_DIR}/tests/support/serviceprocess.h
            LIBRARIES glance_test_support)
add_dependencies(integration_flow plasma-glance plasma-glance-service)
