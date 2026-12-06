#!/bin/sh
# ci/setup.sh build|lint|test|kwin|kit ...: run as root inside ubuntu:24.04. Adds the KDE neon "user"
# archive (the one the televisions run) and installs the packages of the given profiles. "kit" also
# installs the suite's contract kit into /opt/kit-venv.
set -eu
# The contract kit's branch or tag (main once the kit is merged there).
: "${KIT_REF:=feat/contract-kit}"
here=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
echo "c4b8558bd2df11bfb3d35f736a2554cc62def7f40815520b3ee404bce4435412  $here/neon-archive-keyring.asc" | sha256sum -c -
install -D -m 644 "$here/neon-archive-keyring.asc" /etc/apt/keyrings/neon-archive-keyring.asc
printf 'Types: deb\nURIs: http://archive.neon.kde.org/user\nSuites: noble\nComponents: main\nSigned-By: /etc/apt/keyrings/neon-archive-keyring.asc\n' \
    > /etc/apt/sources.list.d/neon.sources
packages="build-essential cmake ninja-build pkg-config qt6-base-dev qt6-declarative-dev qt6-multimedia-dev qt6-wayland-dev liblayershellqtinterface-dev dbus-daemon python3-venv curl file"
for profile in "$@"; do
    case "$profile" in
        build) ;;
        lint) packages="$packages shellcheck" ;;
        test) packages="$packages qt6-multimedia qt6-wayland layer-shell-qt libgl1-mesa-dri" ;;
        # KWin pulls in the PipeWire client library but not its client.conf (in pipewire-bin), and
        # Qt's audio output then never lets a video start; the televisions have all of PipeWire.
        kwin) packages="$packages kwin-wayland libegl-mesa0 pipewire-bin" ;;
        kit) packages="$packages git" ;;
        *) echo "unknown profile: $profile" >&2; exit 2 ;;
    esac
done
export DEBIAN_FRONTEND=noninteractive
apt-get update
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
