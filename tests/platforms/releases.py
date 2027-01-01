"""The releases the platform tests install, made as root before them: /opt/releases/<version>/ for

    0.0.0   the release files of this commit, as ci/package.sh made them
    9.0.0   the same source, newer, with programs built on this system
    9.0.1   newer still, and broken: it passes its self-check and ends as soon as it is started
    9.0.2   newer still, and worse: it takes its name on the bus, which is when systemd calls it
            started, and ends a second later, every time
    9.0.3   (fedora) newer, with the programs of 0.0.0, which do not fit there: it has to be built
    9.0.4   (fedora) the same, and its source cannot be built
    0.7.0   (fedora, ubuntu) the release televisions have now, as published

and suite.pyz, the suite's released program with 0.0.0 in its tested set. Where the published programs
cannot run (alpine), the three carry them all the same, so that they have to be passed over."""

from __future__ import annotations

import hashlib
import io
import shutil
import subprocess
import sys
import tarfile
import tempfile
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
NAME = "plasma-glance"
NEW, BROKEN, CRASHING, FOREIGN, UNBUILDABLE = "9.0.0", "9.0.1", "9.0.2", "9.0.3", "9.0.4"
# What 9.0.1 and 9.0.2 are made of instead of Glance's own sources, quickly built.
ENDS = r"""
#include <QCoreApplication>
#include <QDBusConnection>

#include <unistd.h>

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    if (app.arguments().mid(1) == QStringList{QStringLiteral("--self-check")})
        return 0;
#ifdef TAKES_THE_NAME
    if (!QDBusConnection::sessionBus().registerService(QStringLiteral("org.bigscreen.Glance")))
        return 4;
    sleep(1);
    _exit(3);
#endif
    return 3;
}
"""
TARGETS = """add_executable(plasma-glance ends.cpp)
add_executable(plasma-glance-service ends.cpp)
foreach(program plasma-glance plasma-glance-service)
    target_link_libraries(${program} PRIVATE Qt6::Core Qt6::DBus)
endforeach()
"""


def break_it(source: Path, version: str) -> None:
    """The same release but for its programs: the build's description keeps everything around them."""
    path = source / "CMakeLists.txt"
    text = path.read_text()
    first, rest = text.split("add_subdirectory(qml)\nadd_subdirectory(src)\n")
    targets = TARGETS
    if version == CRASHING:
        targets += "target_compile_definitions(plasma-glance-service PRIVATE TAKES_THE_NAME)\n"
    path.write_text(first + targets + rest)
    (source / "ends.cpp").write_text(ENDS if version != UNBUILDABLE else "#error this release cannot be built\n")


def run(*argv) -> None:
    subprocess.run([str(a) for a in argv], check=True)


def pack(folder: Path, target: Path) -> None:
    with tarfile.open(target, "w:gz") as tar:
        tar.add(folder, folder.name)


def prefix() -> list[str]:
    """Where the Qt SDK is the system's Qt (ci/setup-sdk.sh), a build has to be told."""
    sdk = Path("/opt/qt/6.12.0/gcc_64")
    return [f"-DCMAKE_PREFIX_PATH={sdk}"] if sdk.exists() else []


def finish(release: Path, suite: Path, version: str) -> None:
    """artifacts.json, get.sh and SHA256SUMS beside the archives in `release`."""
    run(sys.executable, "-I", "-B", ROOT / "ci/artifacts.py", "--suite", suite, "--version", version, release)
    shutil.copy(ROOT / "packaging/get.sh", release)
    names = sorted(path.name for path in release.iterdir())
    sums = [f"{hashlib.sha256((release / name).read_bytes()).hexdigest()}  {name}\n" for name in names]
    (release / "SHA256SUMS").write_text("".join(sums))


def make(version: str, inputs: Path, out: Path, work: Path, suite: Path, build: bool) -> None:
    """A release of `version` from the source tarball of 0.0.0."""
    release = out / version
    release.mkdir()
    source = work / f"{NAME}-{version}"
    with tarfile.open(inputs / f"{NAME}-0.0.0-source.tar.gz") as tar:
        tar.extractall(work, filter="data")
    (work / f"{NAME}-0.0.0").rename(source)
    (source / "VERSION").write_text(version + "\n")
    if version in (BROKEN, CRASHING, UNBUILDABLE):
        break_it(source, version)
    pack(source, release / f"{NAME}-{version}-source.tar.gz")
    tree = work / f"{NAME}-{version}-x86_64"
    if build:
        made = work / f"build-{version}"
        run("cmake", "-S", source, "-B", made, "-DCMAKE_BUILD_TYPE=Release", "-DBUILD_TESTING=OFF",
            f"-DGLANCE_VERSION={version}", f"-DCMAKE_INSTALL_PREFIX={tree}", *prefix())
        run("cmake", "--build", made, "-j4")
        run("cmake", "--install", made, "--strip")
    else:
        with tarfile.open(inputs / f"{NAME}-0.0.0-x86_64.tar.gz") as tar:
            tar.extractall(work, filter="data")
        (work / f"{NAME}-0.0.0").rename(tree)
        info = tree / f"share/{NAME}/BUILD-INFO"
        info.write_text(info.read_text().replace("version=0.0.0\n", f"version={version}\n"))
    pack(tree, release / f"{NAME}-{version}-x86_64.tar.gz")
    finish(release, suite, version)


def pinned(suite: Path, out: Path) -> None:
    """The suite's program with this commit's release in its tested set."""
    sys.path.insert(0, str(suite))
    from bigscreen_suite import versions

    entry = hashlib.sha256((out / "0.0.0/get.sh").read_bytes()).hexdigest()
    with zipfile.ZipFile(suite) as old, (out / "suite.pyz").open("wb") as file:
        file.write(b"#!/usr/bin/env python3\n")
        inside = io.BytesIO()
        with zipfile.ZipFile(inside, "w", zipfile.ZIP_DEFLATED) as new:
            for item in old.infolist():
                data = old.read(item)
                if item.filename == "bigscreen_suite/data/versions.toml":
                    data = versions.rewrite(data.decode(), NAME, "0.0.0", entry).encode()
                new.writestr(item, data)
        file.write(inside.getvalue())
    (out / "suite.pyz").chmod(0o755)


def main(platform: str, inputs: Path, out: Path) -> None:
    out.mkdir(parents=True)
    suite = next((inputs / "suite").glob("bigscreen-suite-*.pyz"))
    (out / "0.0.0").mkdir()
    for path in inputs.iterdir():
        if path.is_file():
            shutil.copy(path, out / "0.0.0")
    if (inputs / "before").exists():
        shutil.copytree(inputs / "before", out / "0.7.0")
    shutil.copy(inputs / "suite/bigscreen_probe.py", out)
    with tempfile.TemporaryDirectory() as work:
        for version in (NEW, BROKEN, CRASHING):
            make(version, inputs, out, Path(work), suite, build=platform != "alpine")
        for version in (FOREIGN, UNBUILDABLE) if platform == "fedora" else ():
            make(version, inputs, out, Path(work), suite, build=False)
    pinned(suite, out)
    run("chmod", "-R", "a+rX", out)


if __name__ == "__main__":
    main(sys.argv[1], Path(sys.argv[2]), Path(sys.argv[3]))
