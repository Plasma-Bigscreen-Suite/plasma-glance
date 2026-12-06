#include "textprovider.h"

#include <QVariantMap>

namespace glance {

TextProvider::TextProvider(const Content &content, QObject *parent)
    : ContentProvider(parent), m_content(content) {}

QUrl TextProvider::view() const {
    return viewUrl(m_content.type == QLatin1String("sensor") ? QStringLiteral("SensorView.qml")
                                                             : QStringLiteral("NotificationView.qml"));
}

int TextProvider::autoHeight() const {
    if (m_content.type == QLatin1String("sensor"))
        return 96 + 56 * static_cast<int>(m_content.items.size());
    return m_content.message.isEmpty() ? 120 : 200;
}

void TextProvider::start() {
    setStatus(QStringLiteral("ready"));
}

QVariantList TextProvider::items() const {
    QVariantList items;
    for (const SensorItem &item : m_content.items) {
        items.append(QVariantMap{{QStringLiteral("label"), item.label},
                                 {QStringLiteral("value"), item.value},
                                 {QStringLiteral("unit"), item.unit}});
    }
    return items;
}

} // namespace glance
