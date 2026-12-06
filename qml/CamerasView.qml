// Two to six cameras in a grid; each cell is a camera view of its own provider.
pragma ComponentBehavior: Bound
import QtQuick

Grid {
    id: view

    property var provider
    // The text_scale setting.
    property real textScale: 1
    readonly property int rowCount: view.provider ? Math.ceil(view.provider.cameras.length / view.provider.columns) : 1

    columns: view.provider ? view.provider.columns : 1
    spacing: 4

    Repeater {
        model: view.provider ? view.provider.cameras : []

        delegate: CameraView {
            required property var modelData

            width: (view.width - (view.columns - 1) * view.spacing) / view.columns
            height: (view.height - (view.rowCount - 1) * view.spacing) / view.rowCount
            provider: modelData
            textScale: view.textScale
        }
    }
}
