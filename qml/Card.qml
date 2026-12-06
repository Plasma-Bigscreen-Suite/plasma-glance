// A rounded, high-contrast card with a soft shadow.
import QtQuick

Item {
    id: card

    property real radius: 24
    property real unit: 1
    default property alias content: body.data

    Rectangle {
        anchors.fill: parent
        anchors.topMargin: 6 * card.unit
        anchors.leftMargin: 2 * card.unit
        anchors.rightMargin: -2 * card.unit
        anchors.bottomMargin: -10 * card.unit
        radius: card.radius
        color: "#000000"
        opacity: 0.35
    }

    Rectangle {
        id: body
        anchors.fill: parent
        radius: card.radius
        color: "#e6101418"
        border.color: "#40ffffff"
        border.width: Math.max(1, 2 * card.unit)
        clip: true
    }
}
