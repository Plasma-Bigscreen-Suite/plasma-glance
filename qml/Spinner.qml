// Shown while content loads.
import QtQuick

Item {
    id: spinner

    property real unit: 1

    width: 72 * unit
    height: width

    Rectangle {
        anchors.fill: parent
        radius: width / 2
        color: "transparent"
        border.width: 8 * spinner.unit
        border.color: "#33ffffff"
    }

    Rectangle {
        width: 16 * spinner.unit
        height: width
        radius: width / 2
        color: "#4fd1a5"
        x: (spinner.width - width) / 2
    }

    RotationAnimator on rotation {
        running: spinner.visible
        from: 0
        to: 360
        duration: 1000
        loops: Animation.Infinite
    }
}
