# Couchloom Glance

> **Independent project:** Couchloom Glance is part of the [Couchloom](https://github.com/Plasma-Bigscreen-Suite), an unofficial, independent project for Linux television setups. It is not affiliated with or endorsed by KDE. Existing repository, release, package, command and service identifiers remain unchanged during the naming transition.

Floating overlays, live cameras and fullscreen experiences for a KDE Plasma Bigscreen television.
A notification in a corner, a doorbell camera that can be expanded to the whole screen, a grid of
cameras, a picture, a video, a card of facts with something to choose, or a panel of TV controls,
drawn above every application and above a fullscreen player.

Glance is driven over D-Bus (`org.bigscreen.Glance`), by the `plasma-glance` command and by
`plasma-glance://` links. It is part of the
[Couchloom](https://github.com/Plasma-Bigscreen-Suite/plasma-bigscreen-suite); the
interface it implements is that repository's `docs/contracts.md` (sections 1, 2, 5, 6 and 9).

## Install

As the desktop user on the television (nothing runs as root):

```sh
curl -fsSL https://github.com/Plasma-Bigscreen-Suite/plasma-glance/releases/latest/download/get.sh | sh
```

`get.sh` finds the latest release, downloads its binaries, its source and `SHA256SUMS`, checks
every download against `SHA256SUMS`, and runs the release's `install.sh`. Options go after
`sh -s --`:

```sh
curl -fsSL https://github.com/Plasma-Bigscreen-Suite/plasma-glance/releases/latest/download/get.sh | sh -s -- --no-auto-update
```

| Option | Effect |
| --- | --- |
| `--from-source` | Build from the release's source even when the prebuilt binaries fit. |
| `--no-auto-update` | Turn the nightly update off. Without it, only a first installation turns it on: an update or a second installation leaves one that is switched off as it is. |
| `--no-start` | Install, but start nothing. |
| `--update` | Used by the nightly update: leave a new release staged while the television shows something (exit 75). |
| `--uninstall` | Remove Plasma Glance. |

`PLASMA_GLANCE_VERSION=v1.2.3` installs that release instead of the latest.

The prebuilt binaries are used when they fit: the same processor and C library, Qt and LayerShellQt at
least as new as the release was built with (Qt 6.12.0, LayerShellQt 6.8.4), and every library and
symbol version they need. The installer reads that from the files and starts none that cannot run.
Otherwise it builds the release's source, which needs CMake, a C++20 compiler, make or Ninja, and the
development packages of Qt 6.8 or newer (Base, Declarative, Multimedia, Wayland) and LayerShellQt. Where
something is missing it changes nothing and prints the packages in the words of the system's package
manager (`apt`, `dnf`, `zypper`, `apk`, `pacman`, `xbps-install`, `emerge`, `nix`). On Fedora the
binaries never fit, because its Qt names the private symbols they need differently; it builds there.

What is installed:

```
~/.local/share/plasma-glance/releases/<version>/   the binaries and their files
~/.local/share/plasma-glance/current               link to the release in use
~/.local/share/plasma-glance/update-state.json     what the last update did, and a staged release
~/.local/bin/plasma-glance                         the command and link handler
~/.config/systemd/user/plasma-glance.service       the service, started with the session
~/.config/systemd/user/plasma-glance-update.{service,timer}
~/.local/share/dbus-1/services/org.bigscreen.Glance.service
~/.local/share/applications/plasma-glance-url.desktop   handles plasma-glance:// links
~/.local/share/applications/plasma-glance.desktop       Glance Settings in the application list
~/.config/plasma-glance/settings.json              yours; the installer never writes it
```

### Without systemd

Where no systemd user manager runs, the suite's command (`bigscreen-suite service`) starts the service
and the nightly update, and `services.json` in `~/.local/share/plasma-glance` takes the place of the
units and the D-Bus activation file. Without the suite either, Glance is installed without services: the
installer says so and how to start it yourself. An installation that has systemd units stays with
systemd.

Two things can be missing without keeping Glance from running, and the suite's `doctor` names them with
the remedy: without Qt Multimedia's QML module cameras, pictures and video do not show, and without a
compositor that has the layer-shell protocol no overlay does.

A new release is unpacked and checked (`plasma-glance-service --self-check`) before anything
installed is touched. After switching, the installer waits for the service to answer on D-Bus; if
it does not, the previous release is put back and the new one is recorded in `failed-version`, so
no update tries it again.

To go back to the release before by hand, run its own installer from the folder it is kept in;
`--no-auto-update` keeps the next night from installing the newer one again:

```sh
ls ~/.local/share/plasma-glance/releases
sh ~/.local/share/plasma-glance/releases/<version>/share/plasma-glance/install.sh --no-auto-update
```

### Uninstall

```sh
~/.local/share/plasma-glance/current/share/plasma-glance/install.sh --uninstall
```

This stops the service and removes everything above except `~/.config/plasma-glance`.
If stopping an installed service or timer fails, the uninstaller reports the unit and keeps
the installed files. Correct the user-service error and run the same command again.

### Updates

Glance never switches releases while it shows something. When an update has to wait, the new
release stays staged and is switched to at the next of the moments below at which Glance is idle.

`plasma-glance update` runs:

- every night at 04:40, started by the user timer `plasma-glance-update.timer` (systemd delays it
  by up to half an hour so not every television asks GitHub at once); a night missed while the
  computer was off or asleep is made up when it is next on;
- 2 minutes after every start of the session (boot or login), started by the same timer. The
  same random delay of up to half an hour applies, so this run comes 2 to 32 minutes after the
  start;
- when the computer wakes from suspend (the television's power button suspends it): the Glance
  service hears logind's `PrepareForSleep(false)` on the system bus and starts
  `plasma-glance-update.service`. Without a system bus or logind there is no such run;
- when Glance becomes idle after showing something, if a staged release is waiting: the Glance
  service starts `plasma-glance-update.service`, at most once every 10 minutes;
- when you choose Update now in Glance Settings, or run `plasma-glance update` by hand.

Each run first switches to a staged release that is waiting (from its own copy, without the
network); otherwise it asks GitHub for the latest release and installs it when it is newer than
the installed one and has not failed here before. A run that fails (for example with no network)
or has to wait is tried again five minutes later, at most four times an hour. A staged release is
forgotten only when it is switched to, when a release at least as new is installed some other way,
or when it fails its check.

Where the released programs do not fit, an update builds the release here. It uses half of the
processors (four at most) at the lowest priority (`nice -n 19`). A build that fails is not tried again
every night: the reason stays in the record (and in `build-failed` beside it) until a newer release
comes, or until you choose Update now or run `plasma-glance update` in a terminal. A release that was
built here says so as long as it is installed: in Glance Settings, in the record of every check and as
`built_here` in `plasma-glance state`.

What the last run did is kept in `~/.local/share/plasma-glance/update-state.json` (the time, the
result, and the staged release with the reason it waits). Glance Settings shows it.

With the timer off (`--no-auto-update`, `systemctl --user disable --now plasma-glance-update.timer`
or the Nightly update switch in Glance Settings) none of the automatic runs happen: not at night,
not at the start of the session, not on wake and not when Glance becomes idle.

## Use

```sh
plasma-glance show --notify "Doorbell" --message "Someone is at the door"
plasma-glance show --camera camera.front_door --mode interactive
plasma-glance open tv-controls
plasma-glance dismiss --all
plasma-glance state
plasma-glance settings
plasma-glance settings --close
```

**Glance Settings**, in the application list or `plasma-glance settings`, is a window for the
remote: the status, every setting, the nightly update, a test notification and the TV controls.

- [docs/commands.md](docs/commands.md): every command and option, and the D-Bus requests.
- [docs/deep-links.md](docs/deep-links.md): `plasma-glance://` links.
- [docs/settings.md](docs/settings.md): the settings window and `settings.json`.
- [docs/security.md](docs/security.md): trusted origins, the lock, logs, links, downloads.
- [docs/home-assistant.md](docs/home-assistant.md): Home Assistant and remote-button examples.

## The quick menu

`plasma-glance open tv-controls` (or a remote button that sends it) opens the quick menu: a
translucent panel on the left with every TV control on one page, operated with the arrow keys, OK
and Back. Pressing the button again while it is open does not open a second one. See
[docs/commands.md](docs/commands.md#the-quick-menu-tv-controls) for every tile.

| 1920x1080 | 1280x720 |
| --- | --- |
| ![The quick menu at 1080p, Pause focused](docs/screenshots/quick-menu-1080p.png) | ![The quick menu at 720p](docs/screenshots/quick-menu-720p.png) |
| ![The Volume level at 1080p, Louder focused](docs/screenshots/quick-menu-volume-1080p.png) | ![The Volume level at 720p](docs/screenshots/quick-menu-volume-720p.png) |

## Camera cards

A camera card takes the shape of the camera's picture, so a square doorbell camera is shown whole
in a square card, with its name below the picture. Home Assistant can keep it up until it is
dismissed (`duration` 0) and dismiss or expand it by its `key`; Glance tells every client on the
bus when an overlay is shown, expanded, minimized or dismissed, and why
([docs/commands.md](docs/commands.md#overlay-events)).

| 1920x1080 | 1280x720 |
| --- | --- |
| ![A square camera card at 1080p (a generated test picture)](docs/screenshots/camera-square-1080p.png) | ![A square camera card at 720p](docs/screenshots/camera-square-720p.png) |
| ![A 16:9 camera card at 1080p (a generated test picture)](docs/screenshots/camera-wide-1080p.png) | ![A 16:9 camera card at 720p](docs/screenshots/camera-wide-720p.png) |

## Timer and weather cards

Plasma Assist shows its longer answers as cards above the programme: a `timer` with a large
countdown and a `weather` card with the current conditions and the next hours. Glance only shows
them; Back closes them.

| 1920x1080 | 1280x720 |
| --- | --- |
| ![A timer card at 1080p](docs/screenshots/timer-1080p.png) | ![A timer card at 720p](docs/screenshots/timer-720p.png) |
| ![A weather card at 1080p](docs/screenshots/weather-1080p.png) | ![A weather card at 720p](docs/screenshots/weather-720p.png) |

## Cards to read and to choose from

The content type `card` shows a page of facts that the sender composed, in one of seven layouts: text, labels
with values, a list, steps, posters, a chart or a comparison. With the keyboard it is operated with the arrow
keys, OK and Back. An item or a button that can be chosen holds a reference; OK hands it back through
Bigscreen Bridge. A card cannot run anything on the television
([docs/commands.md](docs/commands.md#cards), [docs/security.md](docs/security.md#cards)).

## During a Dolby Vision film

A player for Dolby Vision films takes the whole display, and no window of the desktop can be seen then. While
the service `org.bigscreen.ExclusiveDisplay` says that a film takes images, Glance draws its cards into the
film instead: notifications, sensor cards, pictures and `card`s, in the same place, size and look. Without
that service, or while nobody plays such a film, nothing changes.

- One card at a time, as always; the others wait in the queue. A card of more pixels than the film takes
  (4,000,000, almost half of a 4K picture) is shown smaller, in its own shape and corner.
- The remote belongs to the film. A card that takes keys on the desktop, such as a timer or the weather, first
  asks the bridge, as always. If the film then gives the display back, the card is shown on the desktop; if
  it does not, the card is shown in the film, to be read only, until it is dismissed or the film ends.
- While the display changes hands, and when the film takes no images, such a card waits and its time
  stands still.
- Cameras, videos and the quick menu are not drawn into the film.

## The pictures on this page

They are drawn offscreen by `tests/component/tst_screenshots.cpp` (set `GLANCE_SHOTS_DIR`
to keep them) over a painted stand-in for the programme. The camera pictures are generated test
pictures; the offscreen renderer draws no video, so the test paints the picture into the rectangle
the card's own video item reports.

## Limits

- One overlay is visible at a time; up to 8 more wait in a queue.
- Pictures, videos and camera streams are fetched only from the origins in `trusted_origins`.
  With an empty list (the default) only content without them works: notifications, sensor cards, cards
  (posters without their pictures), timer and weather cards and TV controls.
- A camera named only by its entity (`--camera camera.front_door`) needs Bigscreen Bridge and its
  Home Assistant integration to turn the entity into signed addresses. Neither is released with
  this support yet; until then such a request answers `unavailable`.
- The quick menu needs Bigscreen Bridge for playback, volume and applications, Home Assistant
  through the bridge for cameras, and Plasma Ambient for the screensaver; what is missing is shown
  as disabled, with the reason.
- Choosing on a card needs Bigscreen Bridge with its `Requests` interface, and for anything to come of it
  Home Assistant connected to the bridge. Glance knows only whether the bridge accepted the choice. If so,
  the card closes, whether or not Home Assistant received it; if not, or without a bridge, the card says
  that Home Assistant did not answer.
- The `dashboard` experience (a Home Assistant dashboard in a web view) exists only in a build
  with `-DGLANCE_WEBENGINE=ON`. That build has never been compiled or run: no machine used for
  testing has the Qt WebEngine development files. Release builds leave it out, and
  `open --experience dashboard` answers `unsupported`.
- Layer-shell surfaces need a Wayland compositor with `wlr-layer-shell` (KWin). On another
  platform Glance shows a plain window.

## Validation log

What has been checked, and where. Anything not listed has not been checked.

| Check | Where | Result |
| --- | --- | --- |
| Unit, component and integration tests (offscreen, private D-Bus, private `HOME`) | KDE neon test machine, Qt 6.11.1, Intel x86_64 | all pass |
| The same, plus layer-shell surfaces under a headless KWin (`kwin_wayland --virtual`) | GitHub Actions, KDE neon container, Qt 6.12 | all pass |
| Line coverage of `src/`, combined over the three levels | both | 100% |
| `install.sh` and `get.sh` (options, rollback, checksum failures) with stubbed system tools | both | all pass |
| Release packaging, then both install paths (prebuilt and from source) into a scratch home | GitHub Actions | pass |
| A whole life (install, repeat, new login, update while busy, update, two kinds of failed update, uninstall) with real programs under a headless KWin | GitHub Actions, containers: Fedora 45 and Ubuntu 24.04 with systemd, Alpine 3.25, a system without a package manager | all pass; partial: no real login, screen or graphics card |
| The suite's contract kit against the built service | GitHub Actions | one check open (see the pull request) |
| The settings window, walked with remote keys only and rendered at 1920x1080 (offscreen) | KDE neon test machine | all pass |

Not yet checked on a television: the settings window on the real screen with the remote and the
on-screen keyboard, anything drawn on its real screen (no overlay has been shown on
a real display), a choice on a card with the real bridge, the install one-liner from a published
release, the nightly update, a link opened from a browser, a real camera stream, Home Assistant, the
remote, audio, and the `dashboard` build.

## Development

```sh
cmake -S . -B build -DGLANCE_COVERAGE=ON -DGLANCE_WERROR=ON && cmake --build build -j"$(nproc)"
ctest --test-dir build -L unit|component|integration --output-on-failure
sh ci/qmllint.sh
sh ci/package.sh 0.0.0          # after ci/setup-sdk.sh, in ubuntu:24.04
sh ci/verify-package.sh 0.0.0
```

CI tests in Fedora 45 and builds the release in `ubuntu:24.04` with the Qt SDK; a separate scheduled
workflow runs the tests and installs the release on KDE neon's own packages. See
[AGENTS.md](AGENTS.md) for the rules the code follows.

### Standard settings editor pilot

The settings text-entry field uses Qt Quick Controls' Basic TextField for its placeholder and
accessible editable-text interface. The existing SettingsController still owns remote key
routing, Save/Cancel, text validation, focus return and when the on-screen keyboard opens. The
surrounding TV focus outline, scale and overscan layout remain application-owned. Qt Quick
Controls 2 is a required Qt module, resolved during CMake configuration; no KDE Frameworks or
new shared service is introduced.

This is the first control migration for audit finding LRS-12. It does not replace every custom
settings delegate or establish runtime/accessibility parity for Ambient, Assist, Remote or
Couchside. Validate physical remote input, screen-reader announcements and the deployed input
method before applying this pattern to more settings surfaces.
