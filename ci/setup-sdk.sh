#!/bin/sh
# ci/setup-sdk.sh: run as root inside ubuntu:24.04, the base of the televisions' system. Prepares
# the release build from Ubuntu's own archive, the Qt SDK and KDE's sources on GitHub:
#   - Qt 6.12.0 from the Qt SDK (aqtinstall, ci/sdk.txt) in /opt/qt/6.12.0/gcc_64;
#   - LayerShellQt 6.8.4 built against it and installed into the same prefix, with the
#     extra-cmake-modules and the CMake (ci/sdk.txt) it needs: Ubuntu's are too old.
# These are the versions the televisions run and releases have been built with. Newer ones would
# raise what a release needs (CI refuses that, see ci.yml). Older ones cannot build it: the
# overlay uses LayerShellQt's setActivateOnShow, which came with 6.5 and Qt 6.9.
# The dynamic linker is told about the SDK, so the installer finds its Qt as it would a system's.
set -eu
qt_version=6.12.0
qt=/opt/qt/$qt_version/gcc_64
# Only for KDE's sources: the release is built with Ubuntu's CMake.
cmake=/opt/aqt-venv/bin/cmake
here=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
# A prepared image (ci/sdk.Dockerfile) is this file, run earlier. It says which file with a hash:
# after any change here or to ci/sdk.txt the image no longer counts and everything is installed now.
marker=${CI_SDK_MARKER:-/etc/ci-sdk-image}
inputs=$(cat "$here/setup-sdk.sh" "$here/sdk.txt" | sha256sum | cut -d' ' -f1)
if [ "$(cat "$marker" 2>/dev/null)" = "$inputs" ]; then
    echo "setup-sdk.sh: prepared image, built from this file ($inputs): nothing to install"
    mkdir -p /tmp/xdg-runtime && chmod 700 /tmp/xdg-runtime
    exit 0
fi
echo "setup-sdk.sh: no prepared image of this file ($inputs): installing everything now"
export DEBIAN_FRONTEND=noninteractive
apt-get update
apt-get install -y --no-install-recommends \
    build-essential cmake ninja-build pkg-config binutils ca-certificates curl file git python3-venv \
    libgl-dev libopengl-dev libegl-dev libxkbcommon-dev libfontconfig1-dev libfreetype-dev \
    libwayland-dev libwayland-bin wayland-protocols libdbus-1-dev libglib2.0-dev \
    libgssapi-krb5-2 libpulse0 fonts-dejavu-core dbus-daemon

python3 -m venv /opt/aqt-venv && /opt/aqt-venv/bin/pip install --quiet -r "$here/sdk.txt"
/opt/aqt-venv/bin/aqt install-qt linux desktop "$qt_version" linux_gcc_64 -m qtmultimedia -O /opt/qt
test "$("$qt/bin/qmake" -query QT_VERSION)" = "$qt_version"

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
# fetch PROJECT TAG COMMIT: the sources of a tag, which must still be that commit. From KDE's
# GitHub mirror: invent.kde.org answers GitHub's runners with 403.
fetch() {
    git init -q "$work/$1"
    git -C "$work/$1" fetch -q --depth 1 "https://github.com/KDE/$1" "refs/tags/$2"
    git -C "$work/$1" -c advice.detachedHead=false checkout -q FETCH_HEAD
    commit=$(git -C "$work/$1" rev-parse HEAD)
    if [ "$commit" != "$3" ]; then
        echo "setup-sdk.sh: $1 $2 is $commit, not $3" >&2
        exit 1
    fi
    rm -rf "$work/$1/.git"
}
# install_kde PROJECT [CMAKE OPTION...]
install_kde() {
    project=$1
    shift
    "$cmake" -S "$work/$project" -B "$work/$project/build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DBUILD_TESTING=OFF -DCMAKE_PREFIX_PATH="$qt" -DCMAKE_INSTALL_PREFIX="$qt" \
        -DCMAKE_INSTALL_LIBDIR=lib "$@"
    "$cmake" --build "$work/$project/build"
    "$cmake" --install "$work/$project/build" >"$work/$project.log"
}
fetch extra-cmake-modules v6.30.0 68483132b87f4d7b953aec94ef51d1234d41f937
install_kde extra-cmake-modules -DBUILD_DOC=OFF
fetch layer-shell-qt v6.8.4 034a61bc3d1dce51906803eeaa8752abff4c297c
# Qt's private Wayland header names a type that Ubuntu's older Wayland headers do not have. It only
# uses pointers to it, so telling the compiler that the type exists is enough.
echo "struct wl_fixes;" >"$work/wl_fixes.h"
install_kde layer-shell-qt -DCMAKE_CXX_FLAGS="-include $work/wl_fixes.h"
test -f "$qt/lib/libLayerShellQtInterface.so.6.8.4"

echo "$qt/lib" >/etc/ld.so.conf.d/qt-sdk.conf
ldconfig
echo "$inputs" >"$marker"
mkdir -p /tmp/xdg-runtime && chmod 700 /tmp/xdg-runtime
