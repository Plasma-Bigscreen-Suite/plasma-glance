# Commands

Everything Glance does is one `Execute` call on the session bus. The `plasma-glance` command and
`plasma-glance://` links build that call for you; programs can make it themselves.

## The command line

```
plasma-glance COMMAND [OPTIONS]
```

| Command | Options |
| --- | --- |
| `show` | exactly one of `--camera ENTITY`, `--image URL`, `--video URL`, `--notify TITLE`; then any of the show options below |
| `open` | `--experience ID` (required), `--camera ENTITY`, `--mode interactive\|fullscreen` |
| `expand` | `--overlay ID` |
| `minimize` | `--overlay ID` |
| `dismiss` | `--overlay ID`, `--all` |
| `toggle` | none |
| `state` | none: prints the `get_state` reply |
| `settings` | `--close` (optional): opens the settings window on the television, or closes it ([settings.md](settings.md)) |
| `update` | none: installs a newer release, if there is one |
| `version` | none |
| `help` | none |

Show options:

| Option | Values |
| --- | --- |
| `--title TEXT` | with `--camera`, `--image`, `--video` |
| `--message TEXT`, `--icon NAME` | with `--notify` only (`NAME` is a freedesktop icon name) |
| `--mode` | `passive` (default), `interactive`, `fullscreen` |
| `--position` | `top_right`, `top_left`, `bottom_right`, `bottom_left`, `center` (default: the `default_position` setting, `top_right`) |
| `--duration SECONDS` | 0..3600, 0 = until dismissed (default: the `default_duration` setting, 30) |
| `--priority N` | 0..100 (default 50) |
| `--key KEY` | 1..64 of `a-z 0-9 _ . -`; a later `show` with the same key replaces it in place |

An option's value may also follow `=` (`--mode=fullscreen`). Every option may be given once.

The command prints Glance's JSON reply. Exit status: 0 when Glance accepted the request, 1 when it
refused it or did not answer (the reason is printed on standard error as `code: message`), 2 when
the command line itself is wrong. `update` exits 0 when it installed a release or there was none
newer, 75 when the television was busy and the new release stays staged (it is recorded in
`update-state.json` and switched to by a later run), and 1 on failure.
`settings` exits 0 when the window is shown, 1 while the session is locked and 3 when Glance is
not reachable. `settings --close` exits 0 when the window is closed or was not open, and 3 when
Glance is not reachable.

Examples:

```sh
plasma-glance show --notify "Washing machine" --message "The wash is done" --icon dialog-information
plasma-glance show --image https://ha.example:8123/local/plan.png --position center --duration 60
plasma-glance show --camera camera.front_door --mode interactive --key doorbell
plasma-glance open --experience camera --camera camera.front_door
plasma-glance open --experience tv-controls
plasma-glance expand
plasma-glance dismiss --all
```

## Experiences

| Id | Parameters | Presentations |
| --- | --- | --- |
| `camera` | a camera: `entity`, and optionally `title`, `sources`, `snapshot_interval` | passive, interactive, fullscreen |
| `cameras` | `cameras`: 2..6 cameras, shown as a grid | passive, interactive, fullscreen |
| `tv-controls` | none | interactive, fullscreen |
| `image` | `url` | passive, interactive, fullscreen |
| `video` | `url` | passive, interactive, fullscreen |
| `dashboard` | `url` | only in a build with Qt WebEngine; otherwise `unsupported` |

`plasma-glance state` lists the experiences this build has under `experiences`.

## Keys

Passive overlays never take the keyboard. Interactive and fullscreen ones do: Escape or Back (the
remote's Back button) minimizes an expanded overlay and closes an experience that was opened
directly. In the TV controls the arrow keys move between buttons and Enter or Select presses one.

## D-Bus

| | |
| --- | --- |
| Bus name and interface | `org.bigscreen.Glance` |
| Object path | `/org/bigscreen/Glance` |
| Method | `Execute(s request) -> s reply` |
| Properties | `Protocol` (`u`, 1), `Version` (`s`), `State` (`s`: `idle`, `passive`, `interactive`, `fullscreen`) |
| Signal | `StateChanged()` |

A request is a JSON object with a fresh `id` (1..128 characters) and a `command`:

```sh
busctl --user call org.bigscreen.Glance /org/bigscreen/Glance org.bigscreen.Glance Execute s \
    '{"id":"a1","command":"show","content":{"type":"notification","title":"Doorbell"},"position":"top_left"}'
```

Commands: `show`, `open`, `expand`, `minimize`, `dismiss`, `toggle` and `get_state`. Their
arguments, the content types (`camera`, `image`, `video`, `notification`, `sensor`, `experience`)
and the error codes are defined in the suite's `docs/contracts.md`, sections 1 and 2; Glance
accepts exactly that and nothing more. The command line offers a subset: sensor cards, `width`,
`aspect`, `margin`, `radius`, `opacity`, `muted`, `pause_media`, `expandable` and `animation` are
available only through `Execute`.

A request repeated with the same `id` returns the first reply and does nothing again.

A second interface on the same object, `org.bigscreen.Glance.Local`, has two methods.
`OpenSettings()` shows the settings window (or raises it), and answers the error
`org.bigscreen.Glance.Error.Locked` while the session is locked; `plasma-glance settings` calls
it. `CloseSettings()` closes the window and does nothing when it is not open; `plasma-glance
settings --close` calls it. The bridge forwards neither.
