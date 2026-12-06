#!/bin/sh
# Install or upgrade Plasma Glance from its latest release, with one line:
#
#   curl -fsSL https://raw.githubusercontent.com/Plasma-Bigscreen-Suite/plasma-glance/main/packaging/get.sh | sh
#
# Options are passed on to the release's install.sh, after "sh -s --":
#
#   curl -fsSL .../get.sh | sh -s -- --no-start
#
# PLASMA_GLANCE_VERSION=v1.2.3 installs that release instead of the latest. Nothing here runs as
# root. Every download is checked against the release's SHA256SUMS before anything is unpacked.
set -eu

# All of it is in a function, so a download that stops halfway runs nothing.
main() {
    repo=Plasma-Bigscreen-Suite/plasma-glance
    releases=${PLASMA_GLANCE_RELEASES:-https://github.com/$repo/releases}
    version=${PLASMA_GLANCE_VERSION:-}

    for tool in curl tar sha256sum; do
        command -v "$tool" >/dev/null 2>&1 || { echo "get.sh needs $tool" >&2; exit 1; }
    done

    if [ -z "$version" ]; then
        # The page of the latest release redirects to that release, whose address ends in its tag.
        page=$(curl -fsSL --max-time 20 -o /dev/null -w '%{url_effective}' "$releases/latest") || page=
        case "$page" in
            */releases/tag/*) version=${page##*/} ;;
            *)
                echo "Cannot find the latest release of Plasma Glance. Is this computer online?" >&2
                exit 1
                ;;
        esac
    fi
    case "$version" in
        v[0-9]*.[0-9]*.[0-9]*) ;;
        *)
            echo "Not a release version: $version" >&2
            exit 1
            ;;
    esac
    case "$version" in
        */* | *' '*)
            echo "Not a release version: $version" >&2
            exit 1
            ;;
    esac
    number=${version#v}

    work=$(mktemp -d "${TMPDIR:-/tmp}/plasma-glance.XXXXXX")
    trap 'rm -rf "$work"' EXIT
    source=plasma-glance-$number-source.tar.gz
    files="$source"
    prebuilt=
    if [ "$(uname -m)" = x86_64 ]; then
        prebuilt=plasma-glance-$number-x86_64.tar.gz
        files="$prebuilt $source"
    fi

    echo "Downloading Plasma Glance $version"
    for file in SHA256SUMS $files; do
        curl -fsSL --max-time 300 -o "$work/$file" "$releases/download/$version/$file" || {
            echo "Cannot download $file of Plasma Glance $version." >&2
            exit 1
        }
    done
    for file in $files; do
        grep -q "  $file\$" "$work/SHA256SUMS" || {
            echo "$file is not listed in SHA256SUMS; nothing was installed." >&2
            exit 1
        }
    done
    (cd "$work" && sha256sum -c --ignore-missing --quiet SHA256SUMS) || {
        echo "The downloads do not match SHA256SUMS; nothing was installed." >&2
        exit 1
    }

    if [ -n "$prebuilt" ]; then
        mkdir "$work/release"
        tar -xzf "$work/$prebuilt" -C "$work/release" --strip-components=1
        sh "$work/release/share/plasma-glance/install.sh" --source-tarball "$work/$source" "$@"
    else
        mkdir "$work/source"
        tar -xzf "$work/$source" -C "$work/source" --strip-components=1
        sh "$work/source/packaging/install.sh" --from-source "$@"
    fi
}

main "$@"
