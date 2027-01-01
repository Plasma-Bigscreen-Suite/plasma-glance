#!/bin/sh
# ci/package.sh VERSION: builds the release assets into dist/ (the prebuilt tarball, the source
# tarball, artifacts.json: what the programs need, read from them, get.sh, SHA256SUMS), after
# ci/setup-sdk.sh and with the Qt it installed. Fails when packaging/fits.awk would refuse the programs
# on a television, and when the suite (ci/suite.txt) would not accept what the release says of itself.
# The workflow then checks that the programs need nothing newer than the televisions have, and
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
# The installer's own question about these programs, with the television's awk (mawk): they fit where
# the SDK's Qt is found, and where it is not, that is what is named.
check_fit() {
    LC_ALL=C LD_LIBRARY_PATH="$1" mawk -f packaging/fits.awk "$(command -v tar)" "$(command -v od)" \
        "$(command -v mawk)" /bin/sh -- "stage/$name"/bin/*
}
said=$(check_fit "$qt/lib") && [ -z "$said" ] || {
    echo "fits.awk under mawk refuses programs that start here: $said" >&2
    exit 1
}
echo "fits.awk under mawk: the programs fit"
# Other programs than those in bin/ would not be compared; the compiler was given no processor, so its
# own default is what they are for.
march=$(c++ -Q --help=target | sed -n 's/^[[:space:]]*-march=[[:space:]]*\([^[:space:]]*\).*/\1/p')
[ "$march" = x86-64 ] || { echo "the compiler builds for $march, not for every x86_64" >&2; exit 1; }
tar -czf "dist/$name-x86_64.tar.gz" -C stage "$name"

git archive --format=tar.gz --prefix="$name/" --add-virtual-file="$name/VERSION:$version" \
    -o "dist/$name-source.tar.gz" HEAD
rm -rf build-suite
sh ci/suite.sh build-suite
python3 -I ci/artifacts.py --suite build-suite/bigscreen-suite-*.pyz --version "$version" \
    --cpu-level x86-64-v1 dist
SUITE_PROBE="$root/build-suite/bigscreen_probe.py" python3 tests/portable/test_fits.py
cp packaging/get.sh dist/get.sh
(cd dist && sha256sum "$name-x86_64.tar.gz" "$name-source.tar.gz" artifacts.json get.sh >SHA256SUMS && cat SHA256SUMS)
