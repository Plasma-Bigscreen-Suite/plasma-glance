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
- Nothing spawns a process except the updater (`src/cli/updater.cpp`), the installer scripts and, where
  systemd does not run Glance, `src/service/updateunits.cpp` (the suite's command).
- The installer finds out what a system can do; it never asks which distribution it is. Package
  managers only word what it prints (`packaging/capabilities.toml`). No program is started before
  `packaging/fits.awk` has read that it fits. That file is Plasma Ambient's, byte for byte: change it
  there first (`ci/fits.txt`).
- On a television with systemd an update changes nothing outside Glance's own folder.
  `tests/portable/test_systemd_unchanged.py` compares every file and call with release 0.7.0, and the
  Fedora and Ubuntu jobs of `ci.yml` do it with real programs.
- `packaging/requirements.json` says what Glance needs and which feature is lost without what. Keep it
  true when code starts to need something; `ci/artifacts.py` checks its form with the suite's own code.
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
- CI and releases do not depend on the KDE neon archive, whose outages would stop every merge and
  release. Lint (`forbid-hosts` in `ci.yml`) fails when anything but documentation names it. Only
  `.github/workflows/neon-live.yml` and its `ci/setup-neon.sh` may: twice a week and on demand they
  run the tests, and install the release, on the televisions' own packages. Nothing waits for that
  workflow; look at it after a change to the overlay window, the media code or the packaging. It says
  so when it failed because the archive is down.
  `.github/workflows/neon-outage.yml` names its servers too: once a month and on demand it runs the
  jobs of `ci.yml` that a pull request waits for with them unreachable. Nothing waits for it. Its
  jobs are a copy of those of `ci.yml`: change both together
  (`tests/portable/test_outage_drill.py` fails otherwise).
- Lint and the tests run in Fedora 45 with its own Qt, LayerShellQt and KWin (`ci/setup.sh`). The
  three levels run one after the other in one job, `ci / unit`, on one build. The unit and component
  tests run side by side: no test may use a fixed port, or a path or bus that another one uses.
- The test levels compile through ccache, whose cache only runs of `main` save. Nothing that is
  released may use a cache or another job's files (`workflow-policy` in `ci.yml` checks it). CI must
  pass without the cache: `.github/workflows/drills.yml` runs it that way every month.
- The release is built in `ubuntu:24.04`, the base of the televisions' system, with Qt 6.12.0 from
  the Qt SDK and LayerShellQt 6.8.4 from source (`ci/setup-sdk.sh`): the versions the televisions
  run. The `elf-floor` steps of `ci.yml` fail a release that needs more than they have. Raise these
  versions, also in `ci/package.sh` and those steps, only after the televisions have the newer ones;
  otherwise every update has to be built on the television. Never build release binaries in Fedora:
  they would need its glibc.
- `package` in `ci.yml` may run in a prepared image: `ubuntu:24.04` after `ci/setup-sdk.sh`
  (`ci/sdk.Dockerfile`, built by `.github/workflows/images.yml`, pushed only from `main`, named by
  digest in `ci/sdk-image.txt`, which only that workflow's pull requests change). The job `images`
  asks the registry first and falls back to plain Ubuntu with a warning; `ci/setup-sdk.sh` installs
  everything unless the image was made from that very file. So a change to `ci/setup-sdk.sh` or
  `ci/sdk.txt` is tested without the image at once. The release job `build` never uses it, and
  nothing secret may be added to `ci/`: the image can be pulled by anyone.
  `gh workflow run ci.yml -f drill=no-prepared-image` shows CI without it.
- Refreshed by hand: the container images' digests (pull the image, take its digest from
  `docker inspect --format '{{index .RepoDigests 0}}'` and replace it in every workflow), the KDE
  tags with their commits in `ci/setup-sdk.sh`, and the neon archive key, for the live workflow only
  (download `https://archive.neon.kde.org/public.key`, compare its fingerprint with the one KDE
  publishes, and update `ci/neon-archive-keyring.asc` and its `sha256sum` in `ci/setup-neon.sh`).

## Layout

- `src/core`: logic without I/O (request parsing, the overlay engine, transitions, geometry, the
  TV-controls model, update decisions). Unit tests.
- `src/service`: the D-Bus service, presenter, overlay window, surface backends, bridge client,
  media pipeline and content providers. Component tests with fakes on a private bus.
- `src/cli`: the command line, link parser, D-Bus client and updater.
- `qml`: the views, compiled into the binaries.
- `packaging`: `install.sh`, `get.sh`, `fits.awk` (do these programs fit?), the systemd user units, the
  D-Bus activation file, `services.json.in` (the same services without systemd), `requirements.json`,
  `capabilities.toml` (package names) and the desktop files.
- `tests/{unit,component,integration}`, `tests/support` (fakes, `with-kwin.sh`, `StubHome`),
  `tests/fixtures` (pictures, an HLS clip, the installer stubs).
- `tests/portable`: the scripts of `packaging` on any POSIX system, with Python's standard library
  only; part of the component level. `tests/platforms`: a whole life on real systems in containers.
- `ci`: setup, per-level runs, packaging (`ci/package.sh`, `ci/verify-package.sh`), what a release says
  of itself (`ci/artifacts.py`, checked with the suite's release in `ci/suite.txt`),
  gcovr and tool pins.

## Commands

```sh
cmake -S . -B build -DGLANCE_COVERAGE=ON -DGLANCE_WERROR=ON && cmake --build build -j"$(nproc)"
ctest --test-dir build -L unit|component|integration --output-on-failure
sh ci/run-level.sh integration        # what CI runs, with coverage and the contract kit
sh ci/qmllint.sh
sh ci/package.sh 0.0.0                # release assets, after ci/setup-sdk.sh
sh ci/verify-package.sh 0.0.0         # installs them, prebuilt and from source
python3 tests/portable/test_portable_install.py   # the scripts alone, on any system
sh tests/platforms/run.sh fedora INPUTS RESULTS   # needs docker and the files of ci/package.sh
```
