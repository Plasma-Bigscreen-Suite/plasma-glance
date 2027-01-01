#!/bin/sh
# The whole life of an installation on a real system, with real programs, a real compositor and what
# really runs services there:
#
#   run.sh PLATFORM INPUTS RESULTS    on a machine with docker, from the repository
#
#   fedora    systemd with a user manager; the released programs cannot run on its Qt
#   ubuntu    systemd on Ubuntu 24.04 with the televisions' Qt and LayerShellQt: nearest to a television
#   stock     Ubuntu 24.04 with nothing but its own, too old Qt
#   alpine    musl, busybox and no systemd: the programs are built there, the suite runs the services
#   unknown   glibc without systemd, an os-release that says nothing, no package manager
#
# INPUTS has the release files of version 0.0.0 (ci/package.sh). The checkout is mounted read-only;
# RESULTS gets the JUnit file. Images are pinned by digest. The rest of the file runs inside:
# `prepare` as root, `test` as the person tv.
set -eu

platform=$1
here=/src/tests/platforms
case $platform in
    fedora) image=fedora:45@sha256:a7d72ba2745b100a3351087472e5ee7b2450af7cf331e7673007e3817612839c ;;
    ubuntu | stock | unknown)
        image=ubuntu:24.04@sha256:168a88cc61bdd95c8f871e3903d4e0a525e340c2b28a70dadd6d1503ecc7c391 ;;
    alpine) image=alpine:3.25@sha256:deacde40308b959536d03736c06b3d40e090189155a25fe244ec5c606cf9dc2e ;;
    *) echo "run.sh: fedora, ubuntu, stock, alpine or unknown, not $platform" >&2; exit 2 ;;
esac
case $platform in fedora | ubuntu) systemd=1 ;; *) systemd=0 ;; esac

# The installation as the person tv before there is anything to build with. What it said, its exit
# status and what it left go to /opt/first, for life.py: said$1.txt, status$1, left$1.txt.
first() {
    mkdir -p /opt/first/release
    tar -xzf /inputs/plasma-glance-0.0.0-x86_64.tar.gz -C /opt/first/release --strip-components=1
    chmod -R a+rX /opt/first
    status=0
    su tv -s /bin/sh -c 'cd && HOME=/home/tv sh /opt/first/release/share/plasma-glance/install.sh \
        --source-tarball /inputs/plasma-glance-0.0.0-source.tar.gz' >"/opt/first/said$1.txt" 2>&1 || status=$?
    echo "$status" >"/opt/first/status$1"
    # Empty folders are no installation.
    find /home/tv/.local /home/tv/.config ! -type d >"/opt/first/left$1.txt" 2>/dev/null || true
    rm -rf /home/tv/.local /home/tv/.config
    cat "/opt/first/said$1.txt"
}
# The line it named, as it is but for the question a person would answer.
named() {
    line=$(sed -n -e 's/^  as root: //p' -e 's/^  sudo //p' /opt/first/said.txt)
    echo "+ $line"
    echo "$line" | sed 's/ install / install -y /' | sh -e
}

prepare() {
    case $platform in
        alpine)
            # busybox stays what sh, awk, od, sha256sum, tar, mv and mktemp are.
            apk add --no-cache python3 curl openssl dbus kwin mesa-dri-gallium mesa-egl mesa-gles libcap-utils \
                font-dejavu qt6-qtdeclarative qt6-qtmultimedia qt6-qtwayland layer-shell-qt
            adduser -D -u 1000 tv
            ;;
        fedora)
            dnf install -y -q --setopt=install_weak_deps=False python3 curl openssl dbus-daemon dbus-tools kwin \
                mesa-dri-drivers mesa-libEGL libcap util-linux shadow-utils dejavu-sans-fonts tar gzip gawk \
                qt6-qtdeclarative qt6-qtmultimedia qt6-qtwayland layer-shell-qt systemd systemd-pam dbus-broker
            useradd --create-home --uid 1000 tv
            ;;
        *)
            export DEBIAN_FRONTEND=noninteractive
            apt-get update
            [ "$platform" != ubuntu ] || apt-get install -y --no-install-recommends systemd systemd-sysv \
                libpam-systemd dbus-user-session
            [ "$platform" = stock ] || apt-get install -y --no-install-recommends curl openssl \
                dbus-daemon dbus-bin kwin-wayland libgl1-mesa-dri libcap2-bin
            apt-get install -y --no-install-recommends python3 ca-certificates
            userdel --remove ubuntu 2>/dev/null  # the image's own, with that number
            useradd --create-home --uid 1000 --shell /bin/bash tv
            ;;
    esac
    if [ "$platform" != stock ]; then
        # A container has no CAP_SYS_NICE, and the kernel refuses a program that asks for it.
        kwin=$(command -v kwin_wayland)
        [ -z "$(getcap "$kwin")" ] || setcap -r "$kwin"
    fi
    case $platform in
        ubuntu | unknown) sh /src/ci/setup-sdk.sh ;;
        *)
            first ""
            named
            ;;
    esac
    if [ "$platform" = stock ]; then
        first -again
        return
    fi
    python3 "$here/releases.py" "$platform" /inputs /opt/releases
    if [ "$systemd" = 0 ]; then
        # The suite starts its supervisor from the desktop's autostart where there is a Plasma desktop.
        printf '#!/bin/sh\nexit 0\n' >/usr/local/bin/plasmashell
        chmod 755 /usr/local/bin/plasmashell
        mkdir -p /run/user/1000
        chown 1000:1000 /run/user/1000
        chmod 700 /run/user/1000
    fi
    if [ "$platform" = unknown ]; then
        # Without Qt Multimedia's QML module, which many systems have in a package of its own.
        rm -r /opt/qt/6.12.0/gcc_64/qml/QtMultimedia
        rm -f /etc/os-release /usr/lib/os-release
        printf 'NAME="?"\nID=%%%%\nVERSION_ID\n' >/etc/os-release
        # Nor the tools to build with: whatever is installed there has to be the prebuilt programs.
        rm -f /usr/bin/apt /usr/bin/apt-get /usr/bin/dpkg /usr/bin/cmake
    fi
}

case ${2:-} in
    prepare) prepare ;;
    test)
        export HOME=/home/tv USER=tv XDG_RUNTIME_DIR=/run/user/1000 PYTHONDONTWRITEBYTECODE=1
        cd "$HOME"
        run="python3 $here/life.py $platform /opt/releases /results/integration.xml"
        if [ "$systemd" = 1 ] || [ "$platform" = stock ]; then
            export DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus
            # shellcheck disable=SC2086
            exec $run
        fi
        # shellcheck disable=SC2086
        exec dbus-run-session -- $run
        ;;
    *)
        inputs=$(realpath "$2")
        results=$(realpath "$3")
        name=glance-$platform
        chmod 777 "$results"
        sh ci/suite.sh "$inputs/suite"
        if [ "$systemd" = 1 ]; then
            # The release televisions have now, to be updated from.
            before=$inputs/before
            mkdir -p "$before"
            (
                cd "$before"
                grep -E '^[0-9a-f]{64}  ' "$OLDPWD/tests/platforms/before.txt" >SHA256SUMS
                version=$(sed -n 's/^version //p' "$OLDPWD/tests/platforms/before.txt")
                while read -r _ file; do
                    curl -fsSL --retry 3 -o "$file" "https://github.com/Plasma-Bigscreen-Suite/plasma-glance/releases/download/v$version/$file"
                done <SHA256SUMS
                sha256sum -c SHA256SUMS
            )
        fi
        set -- --name "$name" --volume "$PWD:/src:ro" --volume "$inputs:/inputs:ro" --volume "$results:/results"
        # What an outage drill made unreachable here (neon-outage.yml) is so inside the container too,
        # which has a hosts file of its own.
        while read -r address host; do
            [ "$address" = 0.0.0.0 ] || continue
            set -- "$@" --add-host "$host:0.0.0.0" --add-host "$host=::"
            echo "run.sh: not reachable in the container either: $host"
        done </etc/hosts
        trap 'docker logs "$name" 2>&1 | tail -n 50; docker rm --force "$name" >/dev/null' EXIT
        if [ "$systemd" = 1 ]; then
            # systemd as process 1 needs its own cgroups, and to mount.
            docker run --detach "$@" --privileged --cgroupns private --env container=docker --tmpfs /run \
                "$image" sh -c "sh $here/run.sh $platform prepare >/results/prepare.log 2>&1 && exec /usr/lib/systemd/systemd"
            for attempt in $(seq 1000); do
                state=$(docker exec "$name" systemctl is-system-running 2>/dev/null || true)
                case $state in running | degraded) break ;; esac
                [ "$(docker inspect --format '{{.State.Running}}' "$name")" = true ] && [ "$attempt" != 1000 ] ||
                    { tail -n 80 "$results/prepare.log"; echo "run.sh: systemd did not start: $state"; exit 1; }
                sleep 2
            done
            docker exec "$name" loginctl enable-linger tv
            for attempt in $(seq 60); do
                docker exec "$name" test -S /run/user/1000/bus && break
                [ "$attempt" != 60 ] || { echo "run.sh: no user manager for tv"; exit 1; }
                sleep 1
            done
        else
            docker run --detach --init "$@" "$image" sleep 7200
            docker exec "$name" sh "$here/run.sh" "$platform" prepare >"$results/prepare.log" 2>&1 ||
                { tail -n 80 "$results/prepare.log"; exit 1; }
        fi
        tail -n 8 "$results/prepare.log"
        docker exec --user 1000 "$name" sh "$here/run.sh" "$platform" test
        ;;
esac
