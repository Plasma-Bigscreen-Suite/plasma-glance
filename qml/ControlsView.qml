// The TV controls: what plays, then rows of large buttons. The focus ring follows the provider's
// focusRow and focusColumn; a focused disabled button shows why it is disabled.
pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: view

    property var provider
    // The text_scale setting.
    property real textScale: 1
    readonly property real unit: Math.min(width / 1920, height / 1080) * 1.5
    readonly property var focused: {
        if (!view.provider || view.provider.rows.length === 0)
            return null;
        return view.provider.rows[view.provider.focusRow].items[view.provider.focusColumn];
    }

    Rectangle {
        anchors.fill: parent
        color: "#e6101418"
    }

    Column {
        anchors.fill: parent
        anchors.margins: 48 * view.unit
        spacing: 24 * view.unit

        Text {
            width: parent.width
            visible: text.length > 0
            textFormat: Text.PlainText
            elide: Text.ElideRight
            color: "#ffffff"
            font.pixelSize: 34 * view.unit * view.textScale
            text: view.provider ? view.provider.nowPlaying : ""
        }

        Repeater {
            model: view.provider ? view.provider.rows : []

            delegate: Column {
                id: row

                required property var modelData
                required property int index

                spacing: 10 * view.unit

                Text {
                    textFormat: Text.PlainText
                    color: "#b3ffffff"
                    font.pixelSize: 24 * view.unit * view.textScale
                    text: row.modelData.title
                }

                Row {
                    spacing: 16 * view.unit

                    Repeater {
                        model: row.modelData.items

                        delegate: Rectangle {
                            id: button

                            required property var modelData
                            required property int index
                            readonly property bool hasFocus: view.provider.focusRow === row.index
                                                             && view.provider.focusColumn === button.index

                            width: 220 * view.unit
                            height: 120 * view.unit
                            radius: 16 * view.unit
                            color: button.modelData.active ? "#33ffffff" : "#1affffff"
                            opacity: button.modelData.enabled ? 1 : 0.45
                            border.width: button.hasFocus ? 4 * view.unit : 0
                            border.color: "#ffffff"

                            Column {
                                anchors.centerIn: parent
                                width: parent.width - 24 * view.unit
                                spacing: 8 * view.unit

                                Image {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    width: 48 * view.unit
                                    height: width
                                    sourceSize: Qt.size(width, height)
                                    source: "image://icon/" + button.modelData.icon
                                }

                                Text {
                                    width: parent.width
                                    horizontalAlignment: Text.AlignHCenter
                                    textFormat: Text.PlainText
                                    elide: Text.ElideRight
                                    color: "#ffffff"
                                    font.pixelSize: 22 * view.unit * view.textScale
                                    text: button.modelData.label
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    Text {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 48 * view.unit
        textFormat: Text.PlainText
        wrapMode: Text.WordWrap
        color: "#ffffff"
        font.pixelSize: 26 * view.unit * view.textScale
        text: {
            if (!view.provider)
                return "";
            if (view.provider.message.length > 0)
                return view.provider.message;
            return view.focused && !view.focused.enabled ? view.focused.reason : "";
        }
    }
}
