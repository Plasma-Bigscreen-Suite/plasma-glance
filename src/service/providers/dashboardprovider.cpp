#include "dashboardprovider.h"

#include "urls.h"

namespace glance {

DashboardProvider::DashboardProvider(const QUrl &url, const QStringList &trustedOrigins, QObject *parent)
    : ContentProvider(parent), m_url(url), m_trustedOrigins(trustedOrigins) {}

QUrl DashboardProvider::view() const {
    return viewUrl(QStringLiteral("DashboardView.qml"));
}

void DashboardProvider::start() {
    setStatus(QStringLiteral("loading"));
}

bool DashboardProvider::allows(const QUrl &target) const {
    return checkUrl(target.toString(QUrl::FullyEncoded), m_trustedOrigins) == UrlVerdict::Ok;
}

void DashboardProvider::loaded(bool ok) {
    if (ok)
        setStatus(QStringLiteral("ready"));
    else
        setStatus(QStringLiteral("error"), QStringLiteral("The dashboard could not be loaded"));
}

} // namespace glance
