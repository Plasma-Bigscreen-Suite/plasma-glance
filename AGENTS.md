# Plasma Glance: notes for agents

Overlays, cameras and fullscreen experiences above everything on a Plasma Bigscreen television,
driven over D-Bus (`org.bigscreen.Glance`), the `plasma-glance` command line and
`plasma-glance://` links. The interface is the suite's contract (`plasma-bigscreen-suite`,
`docs/contracts.md`, sections 1, 2, 5, 6 and 9).

## Rules

- Use conventional commit messages (`feat:`, `fix:`, `docs:` ...); they drive releases.
- Never name the tools or assistants used to write the code in commits, pull requests, code or
  docs. Do not add `Co-Authored-By` lines or "Generated with" lines.
- Third-party actions are pinned to a full commit SHA and run on node24.
- Reporting stays read-only: report jobs read and comment, they never change the repository.
- C++20 and Qt >= 6.8 (the televisions run the KDE neon "user" archive). No KDE Frameworks.
- LayerShellQt is included only in `src/service/layershellsurface.cpp`; everything else runs on any
  Qt platform (tests use `offscreen`).
- No logic in QML: views show what a provider exposes. Every `Text` that shows request data uses
  `textFormat: Text.PlainText`.
- Nothing spawns a process except the updater (`src/cli/updater.cpp`) and the installer scripts.
- Tests never use the real session bus, display or home: CTest gives every test its own `HOME` and
  XDG folders, a bus address that cannot work, and runs D-Bus tests under `dbus-run-session`. A
  test that starts a compositor or another desktop process does so only through
  `tests/support/with-kwin.sh`, which gives it fresh `HOME`, `XDG_RUNTIME_DIR`, `XDG_CONFIG_HOME`,
  `XDG_CACHE_HOME`, `XDG_STATE_HOME` and `XDG_DATA_HOME` and refuses to start otherwise. Never put
  a comment inside a backslash-continued command line.
- Coverage is 100% of `src/`, combined over the unit, component and integration levels. Exclusions
  live only in `ci/gcovr.cfg`, each with its reason.
- Every merge to `main` is released and installed unattended on televisions by the nightly update.
  Settings (`~/.config/plasma-glance/settings.json`) and the on-disk layout stay backward
  compatible, and `packaging/install.sh` must always be able to roll back to the previous release.
- The CI container is pinned by digest and the KDE neon archive key by checksum
  (`ci/setup.sh`, `ci/neon-archive-keyring.asc`). Both are refreshed by hand: pull
  `ubuntu:24.04`, take its digest from `docker inspect --format '{{index .RepoDigests 0}}'` and
  replace it in every workflow; download the key from `https://archive.neon.kde.org/public.key`,
  compare its fingerprint with the one KDE publishes, and update the file and its `sha256sum` in
  `ci/setup.sh`.

## Layout

- `src/core`: logic without I/O (request parsing, the overlay engine, transitions, geometry, the
  TV-controls model, update decisions). Unit tests.
- `src/service`: the D-Bus service, presenter, overlay window, surface backends, bridge client,
  media pipeline and content providers. Component tests with fakes on a private bus.
- `src/cli`: the command line, link parser, D-Bus client and updater.
- `qml`: the views, compiled into the binaries.
- `packaging`: `install.sh`, `get.sh`, the systemd user units, the D-Bus activation file and the
  link handler's desktop file.
- `tests/{unit,component,integration}`, `tests/support` (fakes, `with-kwin.sh`, `StubHome`),
  `tests/fixtures` (pictures, an HLS clip, the installer stubs).
- `ci`: setup, per-level runs, packaging (`ci/package.sh`), gcovr and tool pins.

## Commands

```sh
cmake -S . -B build -DGLANCE_COVERAGE=ON -DGLANCE_WERROR=ON && cmake --build build -j"$(nproc)"
ctest --test-dir build -L unit|component|integration --output-on-failure
sh ci/run-level.sh integration        # what CI runs, with coverage and the contract kit
sh ci/qmllint.sh
sh ci/package.sh 0.0.0                # release assets and both install paths
```
