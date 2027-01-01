#!/bin/sh
# ci/fits.sh: whether packaging/fits.awk is still the one of Plasma Ambient's newest release
# (ci/fits.txt). Run once a month (drills.yml) and by hand; nothing waits for it.
set -eu
here=$(CDPATH='' cd -- "$(dirname -- "$0")/.." && pwd)
releases=https://github.com/Plasma-Bigscreen-Suite/plasma-ambient/releases
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
page=$(curl -fsSL --retry 3 --max-time 60 -o /dev/null -w '%{url_effective}' "$releases/latest")
version=${page##*/v}
archive=plasma-ambient-$version-source.tar.gz
for file in SHA256SUMS "$archive"; do
    curl -fsSL --retry 3 --max-time 120 -o "$work/$file" "$releases/download/v$version/$file"
done
(cd "$work" && grep "  $archive\$" SHA256SUMS | sha256sum -c -)
tar -xzOf "$work/$archive" "plasma-ambient-$version/packaging/fits.awk" >"$work/fits.awk"
cmp "$work/fits.awk" "$here/packaging/fits.awk" || {
    echo "::error::packaging/fits.awk differs from Plasma Ambient v$version: copy it and update ci/fits.txt"
    exit 1
}
echo "packaging/fits.awk is the one of Plasma Ambient v$version"
