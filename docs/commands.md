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
| `open` | `ID` or `--experience ID` (required), then `--camera ENTITY` or `--params JSON` (the experience's `params` object, passed on unchanged and checked by Glance), `--mode interactive\|fullscreen` |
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
plasma-glance open tv-controls
plasma-glance open timer --mode interactive \
    --params '{"ends_at": 1765280000, "duration": 300, "label": "Tea"}'
plasma-glance open weather --mode interactive --params '{"title": "Home",
    "current": {"condition": "partlycloudy", "temperature": 21.5, "unit": "°C"},
    "hours": [{"time": "15:00", "condition": "rainy", "temperature": 19}]}'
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
| `timer` | `ends_at` (UTC seconds, a number from 0 to 253402300799), `duration` (whole seconds, 1..86400), `label` optional (1..200 characters) | interactive, fullscreen |
| `weather` | `title` optional (1..200), `current`: `{"condition", "temperature", "unit"}`, `hours` optional: 0..8 of `{"time", "condition", "temperature"}` | interactive, fullscreen |
| `dashboard` | `url` | only in a build with Qt WebEngine; otherwise `unsupported` |

`plasma-glance state` lists the experiences this build has under `experiences`.

Every experience is checked strictly: an unknown key, a value out of range or a boolean where a
number belongs is refused with `invalid_request`. Opening an experience that is already shown (or
waiting) with the same parameters answers with its `overlay_id` and opens nothing new, so a remote
button pressed twice never stacks two menus.

`timer` and `weather` are the expanded answers of Plasma Assist. Glance only shows them: their
media policy is `never` (nothing is paused), they are refused while the session is locked, and
Back closes them without changing anything else.

- `timer` counts down to `ends_at` in large digits (`mm:ss`, `h:mm:ss` from an hour on), shows the
  progress over `duration`, and says "Done" from `ends_at` on. The timer belongs to whoever opened
  it; closing the card does not cancel it.
- `weather`: `condition` is a Home Assistant weather condition id (`[a-z-]`, 1..32 characters),
  `temperature` a finite number, `unit` 1..16 characters (`°C`), `time` `HH:MM`. The hours use the
  unit of `current`. The conditions are shown with these icons, and an unknown id with
  `weather-none-available` and its own name:

  | Condition | Icon | Condition | Icon |
  | --- | --- | --- | --- |
  | `clear-night` | `weather-clear-night` | `rainy` | `weather-showers-scattered` |
  | `cloudy` | `weather-overcast` | `snowy` | `weather-snow` |
  | `fog` | `weather-fog` | `snowy-rainy` | `weather-snow-rain` |
  | `hail` | `weather-hail` | `sunny` | `weather-clear` |
  | `lightning` | `weather-storm` | `windy` | `weather-clear-wind` |
  | `lightning-rainy` | `weather-showers-scattered-storm` | `windy-variant` | `weather-few-clouds-wind` |
  | `partlycloudy` | `weather-few-clouds` | `exceptional` | `weather-severe-alert` |
  | `pouring` | `weather-showers` | | |

## The quick menu (`tv-controls`)

A translucent panel on the left edge, inside the overscan-safe margin, with the programme visible
beside it (Plasma Assist uses the right edge). Seven wide tiles in two columns, all on one page at
720p and 1080p:

| | |
| --- | --- |
| Play / Pause | Mute / Unmute |
| Playback › (Back 30 s, Forward 30 s, Play / Pause, Stop) | Volume › (Quieter, Louder, Mute) |
| Apps › (the applications Bigscreen Bridge reports; OK brings one to the front) | Cameras › (the cameras in the settings; OK opens one) |
| Screensaver (starts Plasma Ambient) | |

It opens on the first tile that does something. The arrow keys move one tile and stop at the
edges; OK presses a tile or opens a group (›) as a second level in the same panel; Back goes up
from a second level and closes the menu from the first. A disabled tile says why when it has the
focus. A second level longer than the panel (many cameras on a small screen) moves with the focus
and shows ▲ ▼.

## Keys

Passive overlays never take the keyboard. Interactive and fullscreen ones do: Escape or Back (the
remote's Back button) minimizes an expanded overlay and closes an experience that was opened
directly. In the quick menu the arrow keys move between tiles, Enter or Select presses one, and
Back leaves a second level first. On a video that has the keyboard (expanded or opened directly),
OK pauses and plays on, Left and Right seek 10 seconds back and forward, and a bar shows the
position for a few seconds (for as long as it is paused).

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
