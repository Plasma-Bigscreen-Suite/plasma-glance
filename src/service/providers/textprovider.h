// Notifications and sensor cards: text only, ready at once.
#pragma once

#include "../provider.h"

#include <QVariantList>

namespace glance {

class TextProvider : public ContentProvider {
    Q_OBJECT
    Q_PROPERTY(QString title READ title CONSTANT)
    Q_PROPERTY(QString message READ message CONSTANT)
    Q_PROPERTY(QString icon READ icon CONSTANT)
    Q_PROPERTY(QVariantList items READ items CONSTANT)

public:
    TextProvider(const Content &content, QObject *parent = nullptr);

    QUrl view() const override;
    int autoHeight() const override;
    void start() override;
    void stop() override {}

    QString title() const { return m_content.title; }
    QString message() const { return m_content.message; }
    QString icon() const { return m_content.icon; }
    QVariantList items() const;

private:
    Content m_content;
};

} // namespace glance
