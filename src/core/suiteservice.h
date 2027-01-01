// Where systemd does not run Glance, the suite's command does what systemctl would
// (`bigscreen-suite service`, the suite's docs/contracts.md, section 19). install.sh writes
// services.json into the data directory in exactly that case, so the file is also the record of which
// of the two it is; on systemd there is none.
#pragma once

#include <QByteArray>
#include <QString>

namespace glance {

inline constexpr auto kServicesFile = "services.json";

struct SuiteUnit {
    // The suite knows it.
    bool installed = false;
    bool enabled = false;
};

// What `bigscreen-suite service status NAME --json` said, by its exit status and what it printed; both
// have to agree.
SuiteUnit parseSuiteUnit(int code, const QByteArray &json);

// The suite's command, where the suite always puts it.
QString suiteCommand();

} // namespace glance
