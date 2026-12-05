# The views, compiled into the binaries as the QML module org.bigscreen.glance. Views only: no
# decisions in QML (QML cannot be measured for coverage).
qt_add_library(glance_views STATIC)
qt_add_qml_module(glance_views
    URI org.bigscreen.glance
    VERSION 1.0
    OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/qml/org/bigscreen/glance
    PLUGIN_TARGET glance_viewsplugin
    CLASS_NAME GlanceViewsPlugin
    QML_FILES
        Overlay.qml
        Card.qml
        Spinner.qml
        ErrorState.qml
        NotificationView.qml
        SensorView.qml
        PictureView.qml
        CameraView.qml
        CamerasView.qml
        VideoView.qml
        ControlsView.qml
)
