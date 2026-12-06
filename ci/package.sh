#!/bin/sh
# ci/package.sh VERSION: builds the release assets into dist/ (the prebuilt tarball, the source
# tarball, get.sh, SHA256SUMS) and then installs both of them, the prebuilt binaries and a build
# from source, the way a television would, in a throw-away HOME with stub systemctl and busctl.
# Runs in the CI container after "ci/setup.sh build test".
set -eu
version=$1
case "$version" in
    [0-9]*.[0-9]*.[0-9]*) ;;
    *)
        echo "package.sh: not a version: $version" >&2
        exit 2
        ;;
esac
name=plasma-glance-$version
root=$(pwd)
rm -rf build-release stage dist
mkdir -p stage dist

cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF -DGLANCE_VERSION="$version" \
    -DCMAKE_INSTALL_PREFIX="$root/stage/$name"
cmake --build build-release -j"$(nproc)"
cmake --install build-release
strip "stage/$name/bin/plasma-glance" "stage/$name/bin/plasma-glance-service"
QT_QPA_PLATFORM=offscreen "stage/$name/bin/plasma-glance-service" --self-check
tar -czf "dist/$name-x86_64.tar.gz" -C stage "$name"

git archive --format=tar.gz --prefix="$name/" --add-virtual-file="$name/VERSION:$version" \
    -o "dist/$name-source.tar.gz" HEAD
cp packaging/get.sh dist/get.sh
(cd dist && sha256sum "$name-x86_64.tar.gz" "$name-source.tar.gz" get.sh >SHA256SUMS && cat SHA256SUMS)

# Acceptance: both install paths against these very files. Fresh HOME and XDG folders; systemctl
# and busctl are stubs; nothing is started.
accept() {
    label=$1
    flag=$2
    expect=$3
    home=$(mktemp -d)
    mkdir -p "$home/unpacked" "$home/runtime" "$home/stubs"
    chmod 700 "$home/runtime"
    for stub in systemctl busctl xdg-mime update-desktop-database sudo; do
        ln -s "$root/tests/fixtures/stubs/$stub" "$home/stubs/$stub"
    done
    tar -xzf "dist/$name-x86_64.tar.gz" -C "$home/unpacked"
    : >"$home/stub.log"
    set -- --source-tarball "$root/dist/$name-source.tar.gz" --no-start
    [ -z "$flag" ] || set -- "$@" "$flag"
    status=0
    out=$(env HOME="$home" XDG_CONFIG_HOME="$home/.config" XDG_DATA_HOME="$home/.local/share" \
        XDG_CACHE_HOME="$home/.cache" XDG_STATE_HOME="$home/.local/state" XDG_RUNTIME_DIR="$home/runtime" \
        STUB_LOG="$home/stub.log" PATH="$home/stubs:$PATH" \
        sh "$home/unpacked/$name/share/plasma-glance/install.sh" "$@" 2>&1) || status=$?
    printf '%s\n' "$out"
    if [ "$status" != 0 ]; then
        echo "package.sh: the $label install failed" >&2
        exit 1
    fi
    if grep -q SUDO "$home/stub.log"; then
        echo "package.sh: the $label install called sudo" >&2
        exit 1
    fi
    if ! printf '%s\n' "$out" | grep -q "$expect"; then
        echo "package.sh: the $label install did not say: $expect" >&2
        exit 1
    fi
    check=$(QT_QPA_PLATFORM=offscreen HOME="$home" XDG_RUNTIME_DIR="$home/runtime" \
        "$home/.local/share/plasma-glance/current/bin/plasma-glance-service" --self-check)
    echo "$label: $check"
    case "$check" in
        "ok $version "*) ;;
        *)
            echo "package.sh: the $label install does not pass its self-check" >&2
            exit 1
            ;;
    esac
    rm -rf "$home"
}
accept prebuilt "" "Using the prebuilt binaries"
accept "from source" --from-source "Building Plasma Glance $version from source"
echo "package.sh: both install paths work"
