// The root of the overlay window: a card that holds the view of the current content provider.
import QtQuick

Item {
    id: root

    property var provider: null
    required property var model

    readonly property real unit: root.model.scale
    readonly property bool shown: root.provider !== null

    // The view gets the provider as it is created.
    onProviderChanged: root.provider ? loader.setSource(root.provider.view, {"provider": root.provider, "textScale": root.model.textScale}) : loader.setSource("")

    Card {
        id: card
        anchors.fill: parent
        radius: root.model.radius * root.unit
        unit: root.unit
        opacity: root.shown ? root.model.opacity : 0
        // Slide in from the edge the overlay sits on.
        transform: Translate {
            x: root.shown || root.model.animation !== "slide" ? 0 : (root.model.position.endsWith("left") ? -1 : 1) * 64 * root.unit
            Behavior on x {
                enabled: root.model.motionMs > 0
                NumberAnimation { duration: root.model.motionMs; easing.type: Easing.OutCubic }
            }
        }
        Behavior on opacity {
            enabled: root.model.motionMs > 0
            NumberAnimation { duration: root.model.motionMs; easing.type: Easing.OutCubic }
        }

        Loader {
            id: loader
            anchors.fill: parent
        }

        Spinner {
            anchors.centerIn: parent
            unit: root.unit
            visible: root.shown && root.provider.status === "loading"
        }

        ErrorState {
            anchors.fill: parent
            unit: root.unit
            visible: root.shown && root.provider.status === "error"
            text: root.shown ? root.provider.errorText : ""
            room: root.shown ? (root.provider.sentence ?? null) : null
        }
    }
}
