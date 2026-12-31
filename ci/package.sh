#!/bin/sh
# ci/package.sh VERSION: builds the release assets into dist/ (the prebuilt tarball, the source
# tarball, get.sh, SHA256SUMS), after ci/setup-sdk.sh and with the Qt it installed. The
# workflow then checks that the programs need nothing newer than the televisions have, and
# ci/verify-package.sh installs the assets.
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
qt=${QT_SDK:-/opt/qt/6.12.0/gcc_64}
rm -rf build-release stage dist
mkdir -p stage dist

cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF -DGLANCE_VERSION="$version" \
    -DCMAKE_PREFIX_PATH="$qt" -DCMAKE_INSTALL_PREFIX="$root/stage/$name"
cmake --build build-release -j"$(nproc)"
cmake --install build-release
strip "stage/$name/bin/plasma-glance" "stage/$name/bin/plasma-glance-service"
QT_QPA_PLATFORM=offscreen "stage/$name/bin/plasma-glance-service" --self-check
# What the installer compares with the television's libraries: anything newer would make every
# television build the release from source.
grep -qx "qt=6.12.0" "stage/$name/share/plasma-glance/BUILD-INFO"
grep -qx "layershellqt=6.8.4" "stage/$name/share/plasma-glance/BUILD-INFO"
tar -czf "dist/$name-x86_64.tar.gz" -C stage "$name"

git archive --format=tar.gz --prefix="$name/" --add-virtual-file="$name/VERSION:$version" \
    -o "dist/$name-source.tar.gz" HEAD
cp packaging/get.sh dist/get.sh
(cd dist && sha256sum "$name-x86_64.tar.gz" "$name-source.tar.gz" get.sh >SHA256SUMS && cat SHA256SUMS)
