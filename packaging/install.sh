#!/bin/sh
# Installs Plasma Glance for the current user, from an unpacked release or from a source checkout.
# Nothing here runs as root. A release is staged and checked before anything installed is touched;
# if the new release does not come up, the previous one is put back.
#
#   install.sh [--source-tarball FILE] [--from-source] [--update] [--no-auto-update] [--no-start]
#   install.sh --uninstall
#
# Exit status: 0 done, 1 failed, 2 usage, 75 the release is staged and the television is busy. Into
# the file PLASMA_GLANCE_REPORT names, if any, goes one line: why this release cannot be installed,
# or after an update that succeeded, why it does not run yet. A release that was built here says why
# in its share/plasma-glance/BUILT_HERE. The updater writes all of it into its record. A release whose
# build failed here is in build-failed in the data folder, with the reason: the nightly update does not
# build it again.
#
# Whether prebuilt binaries fit is read from the files (fits.awk) before any of them is run. What
# runs the services is found out by choose_services below: unit files that are there stay in use, and
# else the suite says it with BIGSCREEN_SERVICE_BACKEND (its docs/contracts.md, section 19). No
# distribution is asked for by name: package managers only word the instructions this prints.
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

have() { command -v "$1" >/dev/null 2>&1; }

# Runs fits.awk, which compares programs with this system by reading them. Arguments: its last ones.
fits() {
    for tool in tar od awk sh; do
        path=$(command -v "$tool") && set -- "$path" "$@"
    done
    LC_ALL=C awk -f "$here/fits.awk" "$@"
}

# The version of an installed library, from the file name its soname points to
# (libQt6Core.so.6 -> libQt6Core.so.6.11.1 -> 6.11.1); empty when it is not installed. Only glibc has
# the cache that is asked, and musl's program of the same name makes links instead.
runtime_version() {
    [ -e "${GLANCE_ROOT:-}/etc/ld.so.cache" ] || return 0
    path=$(PATH=$PATH:/sbin:/usr/sbin ldconfig -p 2>/dev/null | awk -v lib="$1" '$1 == lib { print $NF; exit }')
    [ -n "$path" ] || return 0
    real=$(readlink -f "$path")
    case "$real" in
        *.so.*) printf '%s\n' "${real##*.so.}" ;;
    esac
}

# The Qt the programs will run with.
runtime_qt() {
    runtime_version libQt6Core.so.6 | grep . && return 0
    if have qtpaths6; then
        qtpaths6 --qt-version 2>/dev/null && return 0
    fi
    if have qmake6; then
        qmake6 -query QT_VERSION 2>/dev/null && return 0
    fi
    # Qt's tools have other names or are not installed: the newest version its library defines.
    minor=$(fits --highest libQt6Core.so.6 Qt_6. 2>/dev/null) && echo "6.$minor"
    return 0
}

info_value() {
    sed -n "s/^$1=//p" "$2" | head -n 1
}

data=${XDG_DATA_HOME:-$HOME/.local/share}/plasma-glance
units=${XDG_CONFIG_HOME:-$HOME/.config}/systemd/user
bin=$HOME/.local/bin
dbus_dir=${XDG_DATA_HOME:-$HOME/.local/share}/dbus-1/services
apps_dir=${XDG_DATA_HOME:-$HOME/.local/share}/applications
here=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)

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

# What runs the services: sets `services` to
#   systemd  its user manager: unit files and systemctl, as it always was
#   suite    `bigscreen-suite service`, which does what systemctl would on any other system
#   none     nothing here; the person is told so
# `called` to 1 when the suite runs this script: it starts and stops the services itself then; and
# `leaving` to 1 when systemd has them and it was asked that it gives them up.
# services.json in the data folder is the record that it is not systemd, and its "backend" which of
# the other two: the programs read it too.
suite_command=$bin/bigscreen-suite
called=0
leaving=0
# The suite puts its command there and nowhere else, and the programs look there (suiteservice.cpp).
find_suite() { [ -x "$suite_command" ]; }
# Runs the suite's command, for a minute at most: one that hangs must not keep this script from going
# back to the release before.
run_suite() {
    "$suite_command" "$@" &
    asked=$!
    (
        sleep "${PLASMA_GLANCE_SUITE_SECONDS:-60}"
        kill -9 "$asked"
    ) >/dev/null 2>&1 &
    watch=$!
    ended=0
    wait "$asked" || ended=$?
    kill "$watch" 2>/dev/null || true
    return "$ended"
}
# How the suite answers for unit $1: 0 it is up, 3 it is not, 4 it does not know it, else it cannot
# say (a suite from before `service`), or nothing the suite could start runs it here (9).
suite_status() {
    answer=$(run_suite service status "$1" --json 2>/dev/null) && code=0 || code=$?
    case "$(printf '%s' "$answer" | tr -d '[:space:]')" in
        *'"backend":"none"'* | *'"backend":"systemd-user"'*) return 9 ;;
    esac
    return "$code"
}
suite_knows() {
    suite_status "$1" && code=0 || code=$?
    [ "$code" = 0 ] || [ "$code" = 3 ]
}
# What services.json says runs the services; one without "backend" is from the suite.
recorded() {
    case "$(tr -d '[:space:]' <"$data/services.json")" in
        *'"backend":"none"'*) echo none ;;
        *) echo suite ;;
    esac
}
choose_services() {
    wanted=${BIGSCREEN_SERVICE_BACKEND:-}
    [ -z "$wanted" ] || called=1
    # What an installation has, stays: a shell in a container, over ssh or under su may not see it,
    # and neither may a suite that runs there. Leaving systemd takes the word of the person, as in
    # the suite: the exact name of what runs the services instead, or auto, which never means none.
    if [ -f "$units/plasma-glance.service" ]; then
        case "$wanted:${BIGSCREEN_SUITE_SERVICE_BACKEND:-}" in
            systemd-user:* | :*) ;;
            "$wanted:$wanted") leaving=1 ;;
            none:*) wanted=refused ;;
            *:auto) leaving=1 ;;
            *) wanted=refused ;;
        esac
        [ "$wanted" != refused ] ||
            fail "systemd runs the services of this installation, and BIGSCREEN_SERVICE_BACKEND is $BIGSCREEN_SERVICE_BACKEND.
Nothing was changed. To take them from systemd on purpose:
  BIGSCREEN_SUITE_SERVICE_BACKEND=$BIGSCREEN_SERVICE_BACKEND bigscreen-suite install"
        if [ "$leaving" = 0 ]; then
            services=systemd
            have systemctl || [ "$called" = 1 ] ||
                fail "systemd runs the services of this installation, and there is no systemctl here.
Nothing was changed. If this system has no systemd any more, let the suite take them over:
  BIGSCREEN_SUITE_SERVICE_BACKEND=auto bigscreen-suite install"
            return
        fi
    fi
    if [ "$called" = 1 ]; then
        case "$wanted" in
            systemd-user) services=systemd ;;
            none) services=none ;;
            *) services=suite ;;
        esac
    elif [ "$update" = 1 ] && [ -f "$data/services.json" ]; then
        # An update changes the release, not who runs it: a suite that does not answer now fails it.
        services=$(recorded)
        [ "$services" = suite ] || ! find_suite || ! suite_knows plasma-glance.service || services=suite
    elif [ -f "$data/services.json" ] && find_suite && suite_knows plasma-glance.service; then
        services=suite
    elif systemctl --user show-environment >/dev/null 2>&1; then
        services=systemd
    elif find_suite; then
        suite_status plasma-glance.service && code=0 || code=$?
        case "$code" in
            0 | 3 | 4) services=suite ;;
            *) services=none ;;
        esac
    else
        services=none
    fi
}
# Stops the units and takes them out of systemd, before anything of theirs is removed: a unit whose
# file is gone cannot be disabled, and its links stay.
leave_systemd() {
    if systemctl --user show-environment >/dev/null 2>&1; then
        for unit in plasma-glance-update.timer plasma-glance.service; do
            [ ! -f "$units/$unit" ] || systemctl --user disable --now "$unit" ||
                fail "could not disable $unit; systemd keeps the services, and nothing was switched"
        done
    fi
    # Without a manager that answers, its links go by hand.
    for link in "$units"/*.wants/plasma-glance.service "$units"/*.wants/plasma-glance-update.timer; do
        [ -L "$link" ] || continue
        rm -f "$link"
        rmdir "${link%/*}" 2>/dev/null || true
    done
}
# What systemctl --user does elsewhere: suite_service VERB UNIT.
suite_service() {
    [ -x "$suite_command" ] || { say "bigscreen-suite was not found, so $2 could not be asked to $1." >&2; return 1; }
    run_suite service "$1" "$2"
}
# After an update, why the service does not run yet though nothing is wrong: without systemd nobody
# may be logged in, or nothing here starts services. Empty: it has to answer, because it was started
# or because nobody could say that it was not.
starts_later() {
    code=gone
    answer=
    if find_suite; then
        answer=$(run_suite service status plasma-glance.service --json 2>/dev/null) && code=0 || code=$?
        answer=$(printf '%s' "$answer" | tr -d '[:space:]')
    fi
    case "$answer" in
        *'"load":"loaded"'*)
            case "$code:$answer" in
                [03]:*'"active":"waiting"'*) echo "; it starts at the next login" ;;
            esac
            ;;
        *'"load":"not-found"'*) [ "$code" != 4 ] || code=gone ;;
    esac
    # Only where the installer wrote down that nobody runs it, and no suite says otherwise.
    if [ "$code" = gone ] && [ "$services" = none ]; then
        echo "; it runs when Glance is started again"
    fi
}

if [ "$uninstall" = 1 ]; then
    described=0
    [ ! -f "$data/services.json" ] || described=1
    if [ "$described" = 1 ] && [ -z "${BIGSCREEN_SERVICE_BACKEND:-}" ] && find_suite; then
        for unit in plasma-glance-update.timer plasma-glance.service; do
            if suite_knows "$unit" && ! suite_service disable "$unit"; then
                fail "could not stop $unit; installed files were kept. Fix the service error and retry --uninstall"
            fi
        done
    fi
    for unit in plasma-glance-update.timer plasma-glance.service; do
        if [ -f "$units/$unit" ] && ! systemctl --user disable --now "$unit"; then
            fail "could not stop $unit; installed files were kept. Fix the user service error and retry --uninstall"
        fi
    done
    rm -f "$units/plasma-glance.service" "$units/plasma-glance-update.service" "$units/plasma-glance-update.timer" \
        "$dbus_dir/org.bigscreen.Glance.service" "$apps_dir/plasma-glance-url.desktop" "$apps_dir/plasma-glance.desktop" \
        "$bin/plasma-glance"
    rm -rf "$data"
    [ "$described" = 1 ] || systemctl --user daemon-reload 2>/dev/null || true
    say "Plasma Glance is removed. Its settings in ${XDG_CONFIG_HOME:-$HOME/.config}/plasma-glance were kept."
    exit 0
fi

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

choose_services

work=$(mktemp -d "${TMPDIR:-/tmp}/plasma-glance-install.XXXXXX")
stage=$data/releases/$version.new
cleanup() {
    rm -rf "$work"
    rm -rf "$stage"
}
trap cleanup EXIT
mkdir -p "$data/releases"
rm -rf "$stage"

# The release in $1 starts here. Every symbol is looked up at once: fits.awk compares versions only.
self_check() {
    LD_BIND_NOW=1 QT_QPA_PLATFORM=offscreen "$1/bin/plasma-glance-service" --self-check >/dev/null 2>&1
}

# Why the files of the release in $1 do not fit this system; empty when nothing speaks against
# them. They are read, not run: another processor's or C library's program must not be started, and
# not under a compatibility layer either.
misfit() {
    { have awk && have od; } || { echo "they cannot be checked without awk and od"; return; }
    reasons=$(fits -- "$1"/bin/* 2>&1) && return
    echo "they do not fit this system: $(printf '%s\n' "$reasons" | awk -F '\t' '
        { printf "%s%s", (NR > 1 ? "; " : ""), (NF > 1 ? $2 : $0) }')"
}

# Why the prebuilt binaries cannot be used; empty when they can.
prebuilt_problem() {
    [ -n "$release" ] || { echo "no prebuilt binaries here"; return; }
    [ "$from_source" = 0 ] || { echo "a build from source was asked for"; return; }
    arch=$(info_value arch "$here/BUILD-INFO")
    [ "$(uname -m)" = "$arch" ] || { echo "they are for $arch, this is $(uname -m)"; return; }
    have=$(runtime_qt)
    { [ -n "$have" ] && ver_ge "$have" "$qt"; } || { echo "they need Qt $qt, this has ${have:-none}"; return; }
    reasons=$(misfit "$release")
    [ -z "$reasons" ] || { echo "$reasons"; return; }
    # This library has no versions in its file to compare.
    lsq=$(info_value layershellqt "$here/BUILD-INFO")
    have=$(runtime_version libLayerShellQtInterface.so.6)
    { [ -n "$have" ] && ver_ge "$have" "$lsq"; } ||
        { echo "they need LayerShellQt $lsq, this has ${have:-none}"; return; }
}

# How to install what building needs, in the words of the package manager that is here. The names
# are in capabilities.toml, by family; without a package manager it knows, what is needed is named
# with each project's address.
package_lines() {
    root="as root: "
    if have sudo; then root="sudo "; elif have doas; then root="doas "; fi
    family=
    prefix=
    after=
    if have nixos-rebuild; then
        family=nix
        command="add to environment.systemPackages in your NixOS configuration, then run nixos-rebuild switch:"
    elif [ -e "${GLANCE_ROOT:-}/run/ostree-booted" ]; then
        family=rpm-fedora
        if have rpm-ostree; then
            command="${root}rpm-ostree install"
            after="then restart the computer"
        else
            command="add these packages to your image definition, rebuild the image and switch to it:"
        fi
    elif have transactional-update; then
        family=rpm-suse
        command="${root}transactional-update pkg install"
        after="then restart the computer"
    elif have zypper; then family=rpm-suse command="${root}zypper install"
    elif have dnf; then family=rpm-fedora command="${root}dnf install"
    elif have apk; then family=apk command="${root}apk add"
    elif have apt || have apt-get; then family=deb command="${root}apt install"
    elif have pacman; then family=pacman command="${root}pacman -S --needed"
    elif have xbps-install; then family=xbps command="${root}xbps-install -S"
    elif have emerge; then family=portage command="${root}emerge --ask"
    elif have nix; then family=nix prefix="nixpkgs#" command="nix profile install"
    fi
    if [ -z "$family" ]; then
        say "  install these with your system's package manager, or build them from source:"
        sed -n -e 's/^title = "\(.*\)"$/    \1:/p' -e 's/^source = "\(.*\)"$/      \1/p' "$here/capabilities.toml"
        return
    fi
    names=$(sed -n "s/^$family = \"\(.*\)\"\$/$prefix\1/p" "$here/capabilities.toml" | tr '\n' ' ')
    say "  $command ${names% }"
    [ -z "$after" ] || say "  $after"
}

# The nightly update runs this, not a person: systemd names the process it started, which is the
# updater (0.7.0's too), and the suite's job says it itself (services.json). A terminal may have
# systemd's variable from what it was started by, which is another program.
nightly() {
    [ -z "${PLASMA_GLANCE_NIGHTLY:-}" ] || return 0
    case "${SYSTEMD_EXEC_PID:-}" in '' | *[!0-9]*) return 1 ;; esac
    case "$(tr '\0' ' ' 2>/dev/null <"${GLANCE_ROOT:-}/proc/$SYSTEMD_EXEC_PID/cmdline")" in
        *"/plasma-glance update "*) return 0 ;;
    esac
    return 1
}

report() { [ -z "${PLASMA_GLANCE_REPORT:-}" ] || printf '%s\n' "$1" >"$PLASMA_GLANCE_REPORT"; }

# Writes down that building this release failed, and why ($1), for the updates of what is installed.
build_failed() {
    [ -z "$current" ] || printf '%s\n%s\n' "$version" "$1" >"$data/build-failed"
}
again="It is built again only for Update now, plasma-glance update or a newer release."

building=0
cannot_build() {
    say "Plasma Glance $version cannot be installed: $1." >&2
    say "Runtime Qt: $(runtime_qt | grep . || echo none); the release was built with Qt ${qt:-unknown}." >&2
    say "To build it from source, install the tools once:" >&2
    package_lines >&2
    say "Nothing that was installed before has been changed." >&2
    lines=$(package_lines | tr -s ' \n' ' ')
    why="the released programs cannot be used ($problem), and $1. Install the tools once: ${lines# }"
    if [ "$building" = 1 ] && [ -n "$current" ]; then
        why="${why% }. $again"
        build_failed "$why"
        say "$again" >&2
    fi
    report "$why"
    exit 1
}

build_from_source() {
    if [ "$update" = 1 ] && [ "$(head -n 1 "$data/build-failed" 2>/dev/null)" = "$version" ] && nightly; then
        report "$(sed -n 2p "$data/build-failed")"
        fail "building Plasma Glance $version failed here before; it is not built again by night"
    fi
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
    generator=
    if ! have make; then
        have ninja || cannot_build "make or ninja is needed to build it"
        generator="-G Ninja"
    fi
    jobs=$(nproc 2>/dev/null || echo 2)
    gently=
    if [ "$update" = 1 ]; then
        # Somebody may be watching: half of the processors, four at most, and only what is left of them.
        jobs=$((jobs / 2))
        [ "$jobs" -ge 1 ] || jobs=1
        [ "$jobs" -le 4 ] || jobs=4
        ! have nice || gently="nice -n 19"
    fi
    say "Building Plasma Glance $version from source (this takes a few minutes)"
    rm -rf "$stage"
    # Already now: the updater kills a build that takes too long, and a computer can run out of memory.
    # Ended early and in good order (the television is switched off) it did not fail. Later it did: the
    # updater gave up after half an hour (0.7.0's) or two, and systemd then ends what is left of it.
    building=1
    # shellcheck disable=SC2034 # the trap uses it
    began=$(date +%s)
    trap '[ $(($(date +%s) - began)) -ge 1500 ] || rm -f "$data/build-failed"; exit 1' HUP INT TERM
    build_failed "the released programs cannot be used ($problem), and building it here did not finish. $again"
    # shellcheck disable=SC2086
    $gently cmake $generator -S "$src" -B "$work/build" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF -DCMAKE_INSTALL_PREFIX="$stage" ||
        cannot_build "the build could not be configured (are the Qt development packages installed?)"
    $gently cmake --build "$work/build" -j"$jobs" || cannot_build "the build failed"
    cmake --install "$work/build" || cannot_build "the build could not be installed"
    self_check "$stage" || cannot_build "the binaries it built do not start"
    trap - HUP INT TERM
    rm -f "$data/build-failed"
    printf '%s\n' "$problem" >"$stage/share/plasma-glance/BUILT_HERE"
}

target=$data/releases/$version
current=$(readlink "$data/current" 2>/dev/null || true)
if [ -n "$release" ] && [ -d "$target" ] && [ "$release" = "$(CDPATH='' cd -- "$target" && pwd)" ]; then
    # 1-3. This is the release an earlier update staged and could not switch to: switch to it as it is.
    # The system may have changed since. Then its files go, and the next run downloads it again.
    reasons=$(misfit "$target")
    if [ -n "$reasons" ]; then
        report "$reasons"
        [ "$current" = "$target" ] || rm -rf "$target"
        fail "the staged Plasma Glance $version cannot be used: $reasons"
    fi
    if ! self_check "$target"; then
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
        if ! self_check "$stage"; then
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
    if [ "$services" = systemd ]; then
        state=$(busctl --user --auto-start=no get-property org.bigscreen.Glance /org/bigscreen/Glance org.bigscreen.Glance State 2>/dev/null) || state='s "idle"'
    else
        # Without systemd there may be no busctl: the release that runs is asked. None that answers: idle.
        state='s "idle"'
        if said=$("$data/current/bin/plasma-glance" state 2>/dev/null); then
            case "$said" in *'"state":"idle"'*) ;; *) state=busy ;; esac
        fi
    fi
    if [ "$state" != 's "idle"' ]; then
        say "The television is busy; the new release stays staged."
        exit 75
    fi
fi

# Writes the units and the D-Bus activation file of release $1, or without systemd its description
# of the services; what it needs, and the desktop entries.
render() {
    from=$1/share/plasma-glance
    mkdir -p "$apps_dir" "$bin"
    if [ "$services" = systemd ]; then
        mkdir -p "$units" "$dbus_dir"
        for unit in plasma-glance.service plasma-glance-update.service; do
            sed -e "s|@DATA@|$data|g" -e "s|@BIN@|$bin|g" "$from/systemd/$unit.in" >"$units/$unit"
        done
        cp "$from/systemd/plasma-glance-update.timer" "$units/plasma-glance-update.timer"
        sed -e "s|@DATA@|$data|g" "$from/dbus/org.bigscreen.Glance.service.in" \
            >"$dbus_dir/org.bigscreen.Glance.service"
        rm -f "$data/services.json"
    else
        # The folder as JSON text, then as sed's replacement.
        folder=$(printf '%s' "$data" | sed -e 's/[\\"]/\\&/g' | sed -e 's/[\\&|]/\\&/g')
        sed -e "s|@DATA@|$folder|g" -e "s|@BACKEND@|$services|" "$from/services.json.in" >"$data/services.json.new"
        replace "$data/services.json.new" "$data/services.json"
        # Units that systemd gave up (leave_systemd) are not used, and D-Bus could start the service
        # through them only.
        rm -f "$units/plasma-glance.service" "$units/plasma-glance-update.service" \
            "$units/plasma-glance-update.timer" "$dbus_dir/org.bigscreen.Glance.service"
    fi
    # What this release needs, for the suite's `doctor`; one without it must not leave the last one's.
    if [ -f "$from/requirements.json" ]; then
        cp "$from/requirements.json" "$data/requirements.json.new"
        replace "$data/requirements.json.new" "$data/requirements.json"
    else
        rm -f "$data/requirements.json"
    fi
    sed -e "s|@BIN@|$bin|g" "$from/applications/plasma-glance-url.desktop.in" >"$apps_dir/plasma-glance-url.desktop"
    # The launcher entry of the settings window; a release older than it has none.
    if [ -f "$from/applications/plasma-glance.desktop.in" ]; then
        sed -e "s|@BIN@|$bin|g" "$from/applications/plasma-glance.desktop.in" >"$apps_dir/plasma-glance.desktop"
    else
        rm -f "$apps_dir/plasma-glance.desktop"
    fi
}

# Renames $1 over $2, also when $2 is a link to a folder: GNU's, busybox's and BSD's mv.
replace() {
    mv -T "$1" "$2" 2>/dev/null || mv -h "$1" "$2" 2>/dev/null || fail "could not write $2"
}

# Points `current` at release $1 in one rename, and everything that names it.
switch_to() {
    [ "$leaving" = 0 ] || leave_systemd
    ln -sfn "$1" "$data/current.new"
    replace "$data/current.new" "$data/current"
    render "$1"
    ln -sf "$data/current/bin/plasma-glance" "$bin/plasma-glance"
    [ "$services" != systemd ] || systemctl --user daemon-reload
    [ "$leaving" = 0 ] || systemctl --user daemon-reload 2>/dev/null || true
    leaving=0
}

# Whether the nightly update that is here was switched off: in Glance Settings, with systemctl or with
# --no-auto-update. Only an installation from nothing turns it on. After --no-start the timer is off
# too, but so is the service.
switched_off() {
    timer=plasma-glance-update.timer
    case "$services" in
        systemd)
            [ -f "$units/$timer" ] || return 1
            case "$(systemctl --user is-enabled "$timer" 2>/dev/null)" in disabled | masked*) ;; *) return 1 ;; esac
            [ "$update" = 1 ] || [ "$(systemctl --user is-enabled plasma-glance.service 2>/dev/null)" = enabled ]
            ;;
        suite)
            suite_knows "$timer" || return 1
            case "$(printf '%s' "$answer" | tr -d '[:space:]')" in *'"enabled":false'*) ;; *) return 1 ;; esac
            ;;
        *) return 1 ;;
    esac
}
stays_off=0
if [ "$start" = 1 ] && [ "$auto_update" = 1 ] && switched_off; then stays_off=1; fi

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

# After a success: the release in use and the one before stay.
tidy() {
    rm -f "$data/failed-version" "$data/build-failed"
    for dir in "$data/releases"/*; do
        [ -d "$dir" ] || continue
        [ "$dir" = "$target" ] || [ "$dir" = "$previous" ] || rm -rf "$dir"
    done
}

# An installation that the suite asked for, or that nothing here can start. The suite starts the
# services itself when this script has ended, and sees whether they stay up.
if [ "$update" = 0 ] && { [ "$services" = none ] || { [ "$services" = suite ] && [ "$called" = 1 ]; }; }; then
    tidy
    say "Plasma Glance $version is installed."
    [ "$called" = 0 ] || exit 0
    say "It was installed WITHOUT its services: nothing here starts it at login or updates it at night,"
    say "because no systemd user manager answers and the suite's command (bigscreen-suite) cannot do it."
    say "  To have both, install the suite, which can run services without systemd, then run this again:"
    say "    curl -fsSL https://github.com/Plasma-Bigscreen-Suite/plasma-bigscreen-suite/releases/latest/download/get.sh | sh"
    say "  When this system does use systemd, run this again from a terminal in your desktop session."
    say "  Until then, in your session: QT_QPA_PLATFORM=wayland $data/current/bin/plasma-glance-service"
    say "  and to update: $bin/plasma-glance update"
    exit 0
fi

# 6. Start. A service that does not start fails the health check below, which puts the previous
# release back: its failure must not end the script here. An update leaves the suite's timer as it is.
started=1
timed=1
later=
case "$services" in
    systemd)
        systemctl --user enable plasma-glance.service
        systemctl --user restart plasma-glance.service || true
        if [ "$stays_off" = 1 ]; then
            :
        elif [ "$auto_update" = 1 ]; then
            systemctl --user enable --now plasma-glance-update.timer
        else
            systemctl --user disable --now plasma-glance-update.timer || true
        fi
        ;;
    suite)
        if [ "$update" = 0 ]; then
            suite_service enable plasma-glance.service || started=0
        fi
        [ "$started" = 0 ] || suite_service restart plasma-glance.service || started=0
        if [ "$update" = 0 ] && [ "$started" = 1 ] && [ "$stays_off" = 0 ]; then
            timer=enable
            [ "$auto_update" = 1 ] || timer=disable
            suite_service "$timer" plasma-glance-update.timer || timed=0
        fi
        [ "$started" = 0 ] || later=$(starts_later)
        ;;
    none)
        say "Nothing here restarts Plasma Glance: log out and in, or start it again yourself."
        later=$(starts_later)
        ;;
esac

# 7. Health check.
healthy=0
[ -z "$later" ] || healthy=1
tries=0
# Tests shorten the wait.
while [ "$healthy" = 0 ] && [ "$started" = 1 ] && [ "$tries" -lt "${PLASMA_GLANCE_HEALTH_TRIES:-10}" ]; do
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
        case "$services" in
            systemd)
                # Starts by hand count for the unit's limit too: a release that ended again and again
                # would keep the one before from being started.
                systemctl --user reset-failed plasma-glance.service 2>/dev/null || true
                systemctl --user restart plasma-glance.service || true
                ;;
            suite) suite_service restart plasma-glance.service || true ;;
        esac
        printf '%s\n' "$version" >"$data/failed-version"
    elif [ "$services" = systemd ]; then
        systemctl --user disable --now plasma-glance.service || true
        say "Plasma Glance $version did not come up. See: journalctl --user -u plasma-glance.service" >&2
    else
        [ "$services" = none ] || suite_service disable plasma-glance.service || true
        say "Plasma Glance $version did not come up. See: $suite_command doctor" >&2
    fi
    exit 1
fi

tidy
if [ -n "$later" ]; then
    report "$later"
    say "Plasma Glance $version is installed$later."
else
    say "Plasma Glance $version is installed and running."
fi
if [ "$stays_off" = 1 ] && [ "$update" = 0 ]; then
    say "Its nightly update is switched off and stays off. To turn it on, use Glance Settings or:"
    if [ "$services" = systemd ]; then
        say "  systemctl --user enable --now plasma-glance-update.timer"
    else
        say "  bigscreen-suite service auto-update plasma-glance-update.timer on"
    fi
fi
[ "$timed" = 1 ] || fail "its nightly update could not be turned on or off. See: $suite_command doctor"
