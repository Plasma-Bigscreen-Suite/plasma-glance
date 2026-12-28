// The bottom of a card: its buttons, then a line with a sentence and which page of how many this is.
// Nothing when it has none of these. The button in focus looks like the tile in focus of the quick menu.
pragma ComponentBehavior: Bound
import QtQuick

Column {
    id: footer

    property var provider
    property var metrics: ({})
    readonly property real unit: footer.metrics.unit ?? 1
    readonly property real gap: footer.metrics.spacing ?? 0

    topPadding: buttons.visible || status.visible ? footer.gap : 0
    spacing: footer.gap

    Grid {
        id: buttons
        objectName: "actions"
        width: parent.width
        visible: actions.count > 0
        columns: footer.metrics.actionColumns ?? 1
        spacing: footer.gap

        Repeater {
            id: actions
            model: footer.provider ? footer.provider.actions : []

            delegate: Rectangle {
                id: action

                required property var modelData
                readonly property bool hasFocus: footer.provider !== null && footer.provider.focusIndex === action.modelData.target

                width: (buttons.width - (buttons.columns - 1) * footer.gap) / buttons.columns
                height: footer.metrics.action
                radius: 14 * footer.unit
                color: action.hasFocus ? "#ffffff" : "#24ffffff"
                border.width: (action.hasFocus ? 6 : 2) * footer.unit
                border.color: action.hasFocus ? "#3daee9" : "#38ffffff"

                Accessible.role: Accessible.Button
                Accessible.name: action.modelData.label
                Accessible.focusable: true
                Accessible.focused: action.hasFocus

                Text {
                    anchors.fill: parent
                    anchors.leftMargin: 14 * footer.unit
                    anchors.rightMargin: 14 * footer.unit
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    textFormat: Text.PlainText
                    maximumLineCount: 1
                    elide: Text.ElideRight
                    // Shrink a long label before eliding it.
                    fontSizeMode: Text.HorizontalFit
                    minimumPixelSize: Math.round((footer.metrics.smallText ?? 1) * 0.8)
                    color: action.hasFocus ? "#101418" : "#ffffff"
                    font.pixelSize: footer.metrics.smallText ?? 1
                    font.bold: action.hasFocus
                    text: action.modelData.label
                }
            }
        }
    }

    // Also there while it is empty, so nothing moves when the sentence comes.
    Item {
        id: status
        width: parent.width
        height: footer.metrics.smallLine ?? 0
        visible: footer.metrics.statusLine ?? false

        // Why nothing came of a choice.
        Text {
            objectName: "sentence"
            width: parent.width - (pageLine.visible ? pageLine.implicitWidth + footer.gap : 0)
            height: parent.height
            visible: text.length > 0
            verticalAlignment: Text.AlignVCenter
            textFormat: Text.PlainText
            maximumLineCount: 1
            elide: Text.ElideRight
            fontSizeMode: Text.HorizontalFit
            minimumPixelSize: Math.max(1, Math.round((footer.metrics.smallText ?? 1) * 0.6))
            color: "#ffffff"
            font.pixelSize: footer.metrics.smallText ?? 1
            font.bold: true
            text: footer.provider ? footer.provider.footerText : ""

            Accessible.role: Accessible.StaticText
            Accessible.name: footer.provider ? footer.provider.footerText : ""
        }

        Text {
            id: pageLine
            objectName: "page"
            anchors.right: parent.right
            height: parent.height
            visible: text.length > 0
            verticalAlignment: Text.AlignVCenter
            textFormat: Text.PlainText
            maximumLineCount: 1
            color: "#c8ffffff"
            font.pixelSize: footer.metrics.smallText ?? 1
            text: footer.provider ? footer.provider.pageText : ""

            Accessible.role: Accessible.StaticText
            Accessible.name: footer.provider ? footer.provider.spokenPage : ""
        }
    }
}
