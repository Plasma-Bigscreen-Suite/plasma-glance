#!/bin/sh
# Only for .github/workflows/neon-live.yml, which nothing waits for: this script and that workflow
# are the only things that may use the live KDE neon archive (lint checks it, see ci.yml).
#
# ci/setup-neon.sh probe: tells whether the archive can be used now.
# ci/setup-neon.sh build|test|kwin|kit ...: run as root inside ubuntu:24.04. Adds the KDE neon
# "user" archive (the one the televisions run) and installs the packages of the given profiles.
# "kit" also installs the suite's contract kit into /opt/kit-venv.
set -eu
archive=http://archive.neon.kde.org/user

# Says that the archive, not Glance, is what failed: as an annotation and in the job's summary.
unreachable() {
    echo "::error title=KDE neon archive unreachable::$1. Nothing was tested on KDE neon; this says nothing about Glance."
    if [ -n "${GITHUB_STEP_SUMMARY:-}" ]; then
        printf '**KDE neon archive unreachable:** %s. Nothing was tested on KDE neon.\n' "$1" >>"$GITHUB_STEP_SUMMARY"
    fi
    exit 1
}

if [ "${1:-}" = probe ]; then
    release=$archive/dists/noble/InRelease
    code=$(curl -sS -L -o /dev/null -w '%{http_code}' --retry 3 --max-time 30 "$release") || code="no answer"
    [ "$code" = 200 ] || unreachable "$release: $code"
    echo "$release: $code"
    exit 0
fi
# The contract kit's branch or tag (main once the kit is merged there).
: "${KIT_REF:=main}"
here=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
echo "c4b8558bd2df11bfb3d35f736a2554cc62def7f40815520b3ee404bce4435412  $here/neon-archive-keyring.asc" | sha256sum -c -
install -D -m 644 "$here/neon-archive-keyring.asc" /etc/apt/keyrings/neon-archive-keyring.asc
printf 'Types: deb\nURIs: %s\nSuites: noble\nComponents: main\nSigned-By: /etc/apt/keyrings/neon-archive-keyring.asc\n' "$archive" \
    > /etc/apt/sources.list.d/neon.sources
packages="build-essential cmake ninja-build pkg-config qt6-base-dev qt6-declarative-dev qt6-multimedia-dev qt6-wayland-dev liblayershellqtinterface-dev dbus-daemon python3-venv curl file"
for profile in "$@"; do
    case "$profile" in
        build) ;;
        test) packages="$packages qt6-multimedia qt6-wayland layer-shell-qt libgl1-mesa-dri" ;;
        # KWin pulls in the PipeWire client library but not its client.conf (in pipewire-bin), and
        # Qt's audio output then never lets a video start; the televisions have all of PipeWire.
        kwin) packages="$packages kwin-wayland libegl-mesa0 pipewire-bin" ;;
        kit) packages="$packages git" ;;
        *) echo "unknown profile: $profile" >&2; exit 2 ;;
    esac
done
export DEBIAN_FRONTEND=noninteractive
# Without Error-Mode=any an archive that does not answer is only a warning.
apt-get -o APT::Update::Error-Mode=any update || unreachable "apt-get update failed"
# shellcheck disable=SC2086
apt-get install -y --no-install-recommends $packages
python3 -m venv /opt/ci-venv && /opt/ci-venv/bin/pip install --quiet -r "$here/requirements.txt"
ln -sf /opt/ci-venv/bin/gcovr /usr/local/bin/gcovr
for profile in "$@"; do
    if [ "$profile" = kit ]; then
        python3 -m venv /opt/kit-venv
        /opt/kit-venv/bin/pip install --quiet "plasma-bigscreen-suite[kit] @ git+https://github.com/Plasma-Bigscreen-Suite/plasma-bigscreen-suite@$KIT_REF"
    fi
done
mkdir -p /tmp/xdg-runtime && chmod 700 /tmp/xdg-runtime
