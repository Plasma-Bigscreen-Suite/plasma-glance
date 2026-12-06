// A web dashboard, in a build with Qt WebEngine only. The provider decides which pages may be
// shown; links elsewhere are refused, and no new window is ever opened (nothing handles
// newWindowRequested).
import QtQuick
import QtWebEngine

Item {
    id: view

    property var provider
    // The text_scale setting.
    property real textScale: 1

    WebEngineView {
        id: web
        anchors.fill: parent
        focus: true
        url: view.provider ? view.provider.url : ""
        profile: WebEngineProfile {
            storageName: "plasma-glance"
            offTheRecord: false
        }
        onNavigationRequested: function (request) {
            if (!view.provider || !view.provider.allows(request.url))
                request.reject();
        }
        onLoadingChanged: function (info) {
            if (!view.provider)
                return;
            if (info.status === WebEngineLoadingInfo.LoadSucceededStatus)
                view.provider.loaded(true);
            else if (info.status === WebEngineLoadingInfo.LoadFailedStatus)
                view.provider.loaded(false);
        }
    }
}
