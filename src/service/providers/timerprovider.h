// The `timer` experience: a large countdown to `ends_at`, its progress over `duration`, and "Done"
// at the end. It only shows the time: the timer belongs to whoever opened it, and closing the card
// changes nothing else.
#pragma once

#include "../provider.h"
#include "cards.h"

#include <QTimer>

namespace glance {

class TimerProvider : public ContentProvider {
    Q_OBJECT
    // The label, or "Timer".
    Q_PROPERTY(QString title READ title CONSTANT)
    Q_PROPERTY(QString text READ text NOTIFY changed)
    Q_PROPERTY(double progress READ progress NOTIFY changed)
    Q_PROPERTY(bool done READ done NOTIFY changed)

public:
    TimerProvider(const Content &content, const ProviderContext &context, QObject *parent = nullptr);

    QUrl view() const override;
    void start() override;
    void stop() override;

    QString title() const;
    QString text() const { return m_face.text; }
    double progress() const { return m_face.progress; }
    bool done() const { return m_face.done; }

Q_SIGNALS:
    void changed();

private:
    void tick();

    Content m_content;
    Clock m_clock;
    TimerFace m_face;
    QTimer m_tick;
};

} // namespace glance
