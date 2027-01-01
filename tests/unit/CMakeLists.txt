foreach(name buildrecord card cards command controls engine events experiences geometry mjpeg protocol request settings sourceplan suiteservice transition update urls)
    glance_test(unit unit_${name} SOURCES tst_${name}.cpp LIBRARIES glance_core glance_cli)
endforeach()
