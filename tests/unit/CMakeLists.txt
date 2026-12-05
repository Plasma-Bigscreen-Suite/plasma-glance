foreach(name command engine experiences geometry mjpeg protocol request settings sourceplan urls)
    glance_test(unit unit_${name} SOURCES tst_${name}.cpp LIBRARIES glance_core glance_cli)
endforeach()
