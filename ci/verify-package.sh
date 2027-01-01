#!/bin/sh
# ci/verify-package.sh VERSION [no-prebuilt]: installs the release assets in dist/ on this system, the
# way a television would, in a throw-away HOME with stub systemctl and busctl. The prebuilt binaries
# and a build from source must both install and pass their self-check. With "no-prebuilt", for a
# system whose Qt the prebuilt binaries cannot use, the installer must find that out by itself and
# build from source. Runs after ci/setup-sdk.sh (Ubuntu with the SDK's Qt) or "ci/setup.sh build
# test" (Fedora with its own Qt); a scheduled workflow also runs it on the televisions' own Qt.
set -eu
version=$1
prebuilt=${2:-prebuilt}
name=plasma-glance-$version
root=$(pwd)
(cd dist && sha256sum -c SHA256SUMS)
# Where the SDK is the system's Qt, a build from source has to be told where it is.
qt=${QT_SDK:-/opt/qt/6.12.0/gcc_64}
if [ -d "$qt" ]; then
    export CMAKE_PREFIX_PATH="$qt"
fi

# Both install paths against these very files. Fresh HOME and XDG folders; systemctl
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
        echo "verify-package.sh: the $label install failed" >&2
        exit 1
    fi
    if grep -q SUDO "$home/stub.log"; then
        echo "verify-package.sh: the $label install called sudo" >&2
        exit 1
    fi
    if ! printf '%s\n' "$out" | grep -q "$expect"; then
        echo "verify-package.sh: the $label install did not say: $expect" >&2
        # Why the prebuilt service does not start here, if that is it: the installer does not say.
        QT_QPA_PLATFORM=offscreen "$home/unpacked/$name/bin/plasma-glance-service" --self-check >&2 || true
        exit 1
    fi
    check=$(QT_QPA_PLATFORM=offscreen HOME="$home" XDG_RUNTIME_DIR="$home/runtime" \
        "$home/.local/share/plasma-glance/current/bin/plasma-glance-service" --self-check)
    echo "$label: $check"
    case "$check" in
        "ok $version "*) ;;
        *)
            echo "verify-package.sh: the $label install does not pass its self-check" >&2
            exit 1
            ;;
    esac
    rm -rf "$home"
}
case "$prebuilt" in
    prebuilt)
        accept prebuilt "" "Using the prebuilt binaries"
        accept "from source" --from-source "Building Plasma Glance $version from source"
        ;;
    no-prebuilt)
        # Found out from the files: the installer does not start programs that cannot run.
        accept fallback "" "they do not fit this system: plasma-glance-service: .*Qt_6_PRIVATE_API"
        ;;
    *)
        echo "verify-package.sh: unknown argument: $prebuilt" >&2
        exit 2
        ;;
esac
echo "verify-package.sh: the release installs"
