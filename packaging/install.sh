#!/bin/sh
# Installs Plasma Glance for the current user, from an unpacked release or from a source checkout.
# Nothing here runs as root. A release is staged and checked before anything installed is touched;
# if the new release does not come up, the previous one is put back.
#
#   install.sh [--source-tarball FILE] [--from-source] [--update] [--no-auto-update] [--no-start]
#   install.sh --uninstall
set -eu

usage() {
    cat <<'USAGE'
Usage: install.sh [options]
  --source-tarball FILE  the release's source, built when the prebuilt binaries do not fit
  --from-source          build from source even when the prebuilt binaries fit
  --update               do not switch while the television shows something (exit 75)
  --no-auto-update       turn the nightly update off
  --no-start             install, but start nothing
  --uninstall            remove Plasma Glance (its settings in ~/.config/plasma-glance stay)
  -h, --help             this text
USAGE
}

say() { printf '%s\n' "$*"; }
fail() {
    printf 'install.sh: %s\n' "$*" >&2
    exit 1
}

# True when the dot-separated version $1 is at least $2.
ver_ge() {
    a=$1
    b=$2
    while [ -n "$a$b" ]; do
        x=${a%%.*}
        y=${b%%.*}
        if [ "$a" = "$x" ]; then a=; else a=${a#*.}; fi
        if [ "$b" = "$y" ]; then b=; else b=${b#*.}; fi
        x=$(printf '%s' "$x" | tr -cd '0-9')
        y=$(printf '%s' "$y" | tr -cd '0-9')
        [ "${x:-0}" -gt "${y:-0}" ] && return 0
        [ "${x:-0}" -lt "${y:-0}" ] && return 1
    done
    return 0
}

# The version of an installed library, from the file name its soname points to
# (libQt6Core.so.6 -> libQt6Core.so.6.11.1 -> 6.11.1); empty when it is not installed.
runtime_version() {
    path=$(ldconfig -p 2>/dev/null | awk -v lib="$1" '$1 == lib { print $NF; exit }')
    [ -n "$path" ] || return 0
    real=$(readlink -f "$path")
    case "$real" in
        *.so.*) printf '%s\n' "${real##*.so.}" ;;
    esac
}

info_value() {
    sed -n "s/^$1=//p" "$2" | head -n 1
}

data=${XDG_DATA_HOME:-$HOME/.local/share}/plasma-glance
units=${XDG_CONFIG_HOME:-$HOME/.config}/systemd/user
bin=$HOME/.local/bin
dbus_dir=${XDG_DATA_HOME:-$HOME/.local/share}/dbus-1/services
apps_dir=${XDG_DATA_HOME:-$HOME/.local/share}/applications
packages="cmake g++ qt6-base-dev qt6-declarative-dev qt6-multimedia-dev qt6-wayland-dev liblayershellqtinterface-dev"

source_tarball=
from_source=0
update=0
auto_update=1
start=1
uninstall=0
while [ $# -gt 0 ]; do
    case "$1" in
        --source-tarball)
            [ $# -ge 2 ] || { usage >&2; exit 2; }
            source_tarball=$2
            shift
            ;;
        --from-source) from_source=1 ;;
        --update) update=1 ;;
        --no-auto-update) auto_update=0 ;;
        --no-start) start=0 ;;
        --uninstall) uninstall=1 ;;
        -h | --help)
            usage
            exit 0
            ;;
        *)
            printf 'install.sh: unknown option %s\n' "$1" >&2
            usage >&2
            exit 2
            ;;
    esac
    shift
done

if [ "$uninstall" = 1 ]; then
    for unit in plasma-glance-update.timer plasma-glance.service; do
        if [ -f "$units/$unit" ] && ! systemctl --user disable --now "$unit"; then
            fail "could not stop $unit; installed files were kept. Fix the user service error and retry --uninstall"
        fi
    done
    rm -f "$units/plasma-glance.service" "$units/plasma-glance-update.service" "$units/plasma-glance-update.timer" \
        "$dbus_dir/org.bigscreen.Glance.service" "$apps_dir/plasma-glance-url.desktop" "$apps_dir/plasma-glance.desktop" \
        "$bin/plasma-glance"
    rm -rf "$data"
    systemctl --user daemon-reload 2>/dev/null || true
    say "Plasma Glance is removed. Its settings in ${XDG_CONFIG_HOME:-$HOME/.config}/plasma-glance were kept."
    exit 0
fi

here=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
if [ -f "$here/BUILD-INFO" ]; then
    # An unpacked release: <root>/share/plasma-glance/install.sh
    release=$(CDPATH='' cd -- "$here/../.." && pwd)
    version=$(info_value version "$here/BUILD-INFO")
    qt=$(info_value qt "$here/BUILD-INFO")
    source_dir=
else
    # A source tree: <root>/packaging/install.sh
    release=
    source_dir=$(CDPATH='' cd -- "$here/.." && pwd)
    qt=
    version=0.0.0-dev
    [ -f "$source_dir/VERSION" ] && version=$(head -n 1 "$source_dir/VERSION")
    from_source=1
fi
case "$version" in
    '' | */* | .*) fail "cannot tell which version this is" ;;
esac

work=$(mktemp -d "${TMPDIR:-/tmp}/plasma-glance-install.XXXXXX")
stage=$data/releases/$version.new
cleanup() {
    rm -rf "$work"
    rm -rf "$stage"
}
trap cleanup EXIT
mkdir -p "$data/releases"
rm -rf "$stage"

self_check() {
    QT_QPA_PLATFORM=offscreen "$stage/bin/plasma-glance-service" --self-check >/dev/null 2>&1
}

# Why the prebuilt binaries cannot be used; empty when they can.
prebuilt_problem() {
    [ -n "$release" ] || { echo "no prebuilt binaries here"; return; }
    [ "$from_source" = 0 ] || { echo "a build from source was asked for"; return; }
    arch=$(info_value arch "$here/BUILD-INFO")
    [ "$(uname -m)" = "$arch" ] || { echo "they are for $arch, this is $(uname -m)"; return; }
    have=$(runtime_version libQt6Core.so.6)
    { [ -n "$have" ] && ver_ge "$have" "$qt"; } || { echo "they need Qt $qt, this has ${have:-none}"; return; }
    lsq=$(info_value layershellqt "$here/BUILD-INFO")
    have=$(runtime_version libLayerShellQtInterface.so.6)
    { [ -n "$have" ] && ver_ge "$have" "$lsq"; } ||
        { echo "they need LayerShellQt $lsq, this has ${have:-none}"; return; }
}

cannot_build() {
    say "Plasma Glance $version cannot be installed: $1." >&2
    say "Runtime Qt: $(runtime_version libQt6Core.so.6 | grep . || echo none); the release was built with Qt ${qt:-unknown}." >&2
    say "To build it from source, install the tools once:" >&2
    say "  sudo apt install $packages" >&2
    say "Nothing that was installed before has been changed." >&2
    exit 1
}

build_from_source() {
    src=$source_dir
    if [ -z "$src" ]; then
        if [ -z "$source_tarball" ] || [ ! -f "$source_tarball" ]; then
            cannot_build "there is no source to build it from"
        fi
        mkdir "$work/source"
        tar -xzf "$source_tarball" -C "$work/source" --strip-components=1 || cannot_build "the source tarball cannot be unpacked"
        src=$work/source
    fi
    if ! command -v cmake >/dev/null 2>&1 || ! { command -v c++ >/dev/null 2>&1 || command -v g++ >/dev/null 2>&1; }; then
        cannot_build "cmake and a C++ compiler are needed to build it"
    fi
    say "Building Plasma Glance $version from source (this takes a few minutes)"
    rm -rf "$stage"
    cmake -S "$src" -B "$work/build" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF -DCMAKE_INSTALL_PREFIX="$stage" ||
        cannot_build "the build could not be configured (are the Qt development packages installed?)"
    cmake --build "$work/build" -j"$(nproc 2>/dev/null || echo 2)" || cannot_build "the build failed"
    cmake --install "$work/build" || cannot_build "the build could not be installed"
    self_check || cannot_build "the binaries it built do not start"
}

target=$data/releases/$version
current=$(readlink "$data/current" 2>/dev/null || true)
if [ -n "$release" ] && [ -d "$target" ] && [ "$release" = "$(CDPATH='' cd -- "$target" && pwd)" ]; then
    # 1-3. This is the release an earlier update staged and could not switch to: switch to it as it is.
    if ! QT_QPA_PLATFORM=offscreen "$target/bin/plasma-glance-service" --self-check >/dev/null 2>&1; then
        printf '%s\n' "$version" >"$data/failed-version"
        fail "the staged Plasma Glance $version does not start here"
    fi
    say "Switching to the staged Plasma Glance $version."
else
    # 1-2. Stage.
    problem=$(prebuilt_problem)
    if [ -z "$problem" ]; then
        mkdir -p "$stage"
        cp -R "$release/bin" "$release/share" "$stage/"
        if ! self_check; then
            problem="they do not start here"
        fi
    fi
    if [ -z "$problem" ]; then
        say "Using the prebuilt binaries of Plasma Glance $version."
    else
        [ -z "$release" ] || say "Not using the prebuilt binaries: $problem."
        build_from_source
    fi

    # 3. Keep the staged release under its version.
    if [ -e "$target" ]; then
        if [ "$current" = "$target" ]; then
            rm -rf "$target.old"
            mv "$target" "$target.old"
            mv "$stage" "$target"
            rm -rf "$target.old"
        else
            rm -rf "$target"
            mv "$stage" "$target"
        fi
    else
        mv "$stage" "$target"
    fi
fi

# 4. Never switch under a person watching something.
if [ "$update" = 1 ]; then
    state=$(busctl --user --auto-start=no get-property org.bigscreen.Glance /org/bigscreen/Glance org.bigscreen.Glance State 2>/dev/null) || state='s "idle"'
    if [ "$state" != 's "idle"' ]; then
        say "The television is busy; the new release stays staged."
        exit 75
    fi
fi

render() {
    from=$1
    mkdir -p "$units" "$dbus_dir" "$apps_dir" "$bin"
    for unit in plasma-glance.service plasma-glance-update.service; do
        sed -e "s|@DATA@|$data|g" -e "s|@BIN@|$bin|g" "$from/share/plasma-glance/systemd/$unit.in" >"$units/$unit"
    done
    cp "$from/share/plasma-glance/systemd/plasma-glance-update.timer" "$units/plasma-glance-update.timer"
    sed -e "s|@DATA@|$data|g" "$from/share/plasma-glance/dbus/org.bigscreen.Glance.service.in" \
        >"$dbus_dir/org.bigscreen.Glance.service"
    sed -e "s|@BIN@|$bin|g" "$from/share/plasma-glance/applications/plasma-glance-url.desktop.in" \
        >"$apps_dir/plasma-glance-url.desktop"
    # The launcher entry of the settings window; a release older than it has none.
    if [ -f "$from/share/plasma-glance/applications/plasma-glance.desktop.in" ]; then
        sed -e "s|@BIN@|$bin|g" "$from/share/plasma-glance/applications/plasma-glance.desktop.in" \
            >"$apps_dir/plasma-glance.desktop"
    else
        rm -f "$apps_dir/plasma-glance.desktop"
    fi
}

switch_to() {
    ln -sfn "$1" "$data/current.new"
    mv -T "$data/current.new" "$data/current"
    render "$1"
    ln -sf "$data/current/bin/plasma-glance" "$bin/plasma-glance"
    systemctl --user daemon-reload
}

# 5. Switch.
previous=$current
[ "$previous" != "$target" ] || previous=
switch_to "$target"
cp "$target/share/plasma-glance/get.sh" "$data/get.sh.new"
mv "$data/get.sh.new" "$data/get.sh"
if command -v xdg-mime >/dev/null 2>&1; then
    xdg-mime default plasma-glance-url.desktop x-scheme-handler/plasma-glance || true
fi
if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database "$apps_dir" || true
fi

if [ "$start" = 0 ]; then
    say "Plasma Glance $version is installed; nothing was started."
    exit 0
fi

# 6. Start. A service that does not start fails the health check below, which puts the previous
# release back: its failure must not end the script here.
systemctl --user enable plasma-glance.service
systemctl --user restart plasma-glance.service || true
if [ "$auto_update" = 1 ]; then
    systemctl --user enable --now plasma-glance-update.timer
else
    systemctl --user disable --now plasma-glance-update.timer || true
fi

# 7. Health check.
healthy=0
tries=0
# Tests shorten the wait.
while [ "$tries" -lt "${PLASMA_GLANCE_HEALTH_TRIES:-10}" ]; do
    if out=$("$data/current/bin/plasma-glance" state 2>/dev/null) && printf '%s' "$out" | grep -q "\"version\":\"$version\""; then
        healthy=1
        break
    fi
    tries=$((tries + 1))
    sleep 1
done

# 8. Roll back.
if [ "$healthy" = 0 ]; then
    if [ -n "$previous" ] && [ -d "$previous" ]; then
        say "Plasma Glance $version did not come up; going back to $(basename "$previous")." >&2
        switch_to "$previous"
        systemctl --user restart plasma-glance.service || true
        printf '%s\n' "$version" >"$data/failed-version"
    else
        systemctl --user disable --now plasma-glance.service || true
        say "Plasma Glance $version did not come up. See: journalctl --user -u plasma-glance.service" >&2
    fi
    exit 1
fi

# 9. Tidy up.
rm -f "$data/failed-version"
for dir in "$data/releases"/*; do
    [ -d "$dir" ] || continue
    [ "$dir" = "$target" ] || [ "$dir" = "$previous" ] || rm -rf "$dir"
done
say "Plasma Glance $version is installed and running."
