// A web dashboard (contracts, section 1, experience "dashboard"). Built only with GLANCE_WEBENGINE.
// The page comes from the validated request, and the view asks before following any link: only
// pages on a trusted origin are shown.
#pragma once

#include "../provider.h"

#include <QStringList>

namespace glance {

class DashboardProvider : public ContentProvider {
    Q_OBJECT
    Q_PROPERTY(QUrl url READ url CONSTANT)

public:
    DashboardProvider(const QUrl &url, const QStringList &trustedOrigins, QObject *parent = nullptr);

    QUrl view() const override;
    void start() override;
    void stop() override {}

    QUrl url() const { return m_url; }
    // True when the page may navigate to `target`.
    Q_INVOKABLE bool allows(const QUrl &target) const;
    // The view reports how loading the page ended.
    Q_INVOKABLE void loaded(bool ok);

private:
    QUrl m_url;
    QStringList m_trustedOrigins;
};

} // namespace glance
