#!/bin/sh
# ci/setup.sh build|lint|test|kwin|kit|ccache ...: run as root inside Fedora (the image ci.yml pins).
# Installs the packages of the given profiles from Fedora's own archive. "kit" also installs the
# suite's contract kit into /opt/kit-venv. The release is not built here: see ci/setup-sdk.sh.
set -eu
# The contract kit's branch or tag (main once the kit is merged there).
: "${KIT_REF:=main}"
here=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
# Python 3.12, the version the televisions run: the kit needs at least that, and its dbus-next
# does not import on Fedora's default interpreter.
packages="gcc-c++ cmake ninja-build pkgconf-pkg-config git tar gzip gawk diffutils findutils file curl
    qt6-qtbase-devel qt6-qtdeclarative-devel qt6-qtmultimedia-devel qt6-qtwayland-devel
    layer-shell-qt-devel dbus-daemon python3.12"
kwin=0
kit=0
for profile in "$@"; do
    case "$profile" in
        build) ;;
        lint) packages="$packages ShellCheck" ;;
        # The camera tests play an H.264 clip: Fedora's FFmpeg decodes it with openh264, and
        # installs an empty stand-in for that library unless the real one is asked for.
        test)
            packages="$packages qt6-qtmultimedia qt6-qtwayland layer-shell-qt mesa-dri-drivers
                openh264 dejavu-sans-fonts google-noto-sans-fonts"
            ;;
        # KWin pulls in the PipeWire client library but not its client.conf, and Qt's audio output
        # then never lets a video start; the televisions have all of PipeWire.
        kwin)
            packages="$packages kwin mesa-libEGL pipewire libcap"
            kwin=1
            ;;
        kit) kit=1 ;;
        # Only for the test levels, whose workflow keeps the cache; never where a release is built.
        ccache) packages="$packages ccache" ;;
        *) echo "unknown profile: $profile" >&2; exit 2 ;;
    esac
done
# shellcheck disable=SC2086
dnf -y -q install --setopt=install_weak_deps=False $packages
if [ "$kwin" = 1 ]; then
    # Fedora gives KWin the file capability CAP_SYS_NICE; a job container may not grant it, and
    # the kernel then refuses to start the program at all.
    bin=$(command -v kwin_wayland)
    [ -z "$(getcap "$bin")" ] || setcap -r "$bin"
fi
python3.12 -m venv /opt/ci-venv && /opt/ci-venv/bin/pip install --quiet -r "$here/requirements.txt"
ln -sf /opt/ci-venv/bin/gcovr /usr/local/bin/gcovr
if [ "$kit" = 1 ]; then
    python3.12 -m venv /opt/kit-venv
    /opt/kit-venv/bin/pip install --quiet "plasma-bigscreen-suite[kit] @ git+https://github.com/Plasma-Bigscreen-Suite/plasma-bigscreen-suite@$KIT_REF"
fi
mkdir -p /tmp/xdg-runtime && chmod 700 /tmp/xdg-runtime
