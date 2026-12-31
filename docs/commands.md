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
| `expand` | `--overlay ID` or `--key KEY` |
| `minimize` | `--overlay ID` or `--key KEY` |
| `dismiss` | `--overlay ID` or `--key KEY`, `--all` |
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
plasma-glance show --camera camera.front_door --key doorbell --duration 0   # until dismissed
plasma-glance dismiss --key doorbell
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

`timer` and `weather` are the expanded answers of Plasma Assist. Glance only shows them: they make no
sound, they are refused while the session is locked, and Back closes them without changing anything
else.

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
position for a few seconds (for as long as it is paused). On a card the arrow keys move the focus and
turn the pages, and OK chooses ([Keys on a card](#keys-on-a-card)).

## D-Bus

| | |
| --- | --- |
| Bus name and interface | `org.bigscreen.Glance` |
| Object path | `/org/bigscreen/Glance` |
| Method | `Execute(s request) -> s reply` |
| Properties | `Protocol` (`u`, 1), `Version` (`s`), `State` (`s`: `idle`, `passive`, `interactive`, `fullscreen`) |
| Signals | `StateChanged()`, `OverlayEvent(s event)` (below) |

A request is a JSON object with a fresh `id` (1..128 characters) and a `command`:

```sh
busctl --user call org.bigscreen.Glance /org/bigscreen/Glance org.bigscreen.Glance Execute s \
    '{"id":"a1","command":"show","content":{"type":"notification","title":"Doorbell"},"position":"top_left"}'
```

Commands: `show`, `open`, `expand`, `minimize`, `dismiss`, `toggle` and `get_state`. Their
arguments, the content types (`camera`, `image`, `video`, `notification`, `sensor`, `experience`,
`card`) and the error codes are defined in the suite's `docs/contracts.md`, sections 1 and 2; Glance
accepts exactly that and nothing more. The command line offers a subset: sensor cards, `card`, `width`,
`aspect`, `margin`, `radius`, `opacity`, `muted`, `pause_media`, `expandable` and `animation` are
available only through `Execute`.

A request repeated with the same `id` returns the first reply and does nothing again.

### Cameras and their shape

A camera card takes the shape of the camera's own picture: a square or a tall camera gets a square
or tall card, a wide one a wide card, and the whole picture is shown, never cropped or stretched.
Its name sits in a strip below the picture. Until the first picture arrives the card is the usual
16:9 one of the requested `width`; when the picture's size is known the card changes to it, keeping
the corner it is anchored to. The card covers the area a 16:9 card of that `width` would (so a
square camera is not smaller than a wide one), stays inside the overscan-safe margin, and never
shows a picture at more than twice its own size. Glance remembers the shape of the last 32 cameras
in memory, so a camera's next card opens in its shape at once. Fullscreen shows the whole picture
with bars where its shape differs from the screen's. This is aspect `auto`, the default for camera
content; an explicit `aspect` (`16:9`, `4:3`, `1:1`) keeps a fixed card with the picture fitted
inside it.

### Cards

The content type `card` is a small page of plain facts that the sender composed, shown with `show` only
(it is not an experience, and the command line and links do not offer it). A card cannot run anything:
what can be chosen on it holds a reference, a word without a meaning to Glance, which goes back through
Bigscreen Bridge when it is chosen ([Choosing](#choosing)).

```sh
busctl --user call org.bigscreen.Glance /org/bigscreen/Glance org.bigscreen.Glance Execute s \
    '{"id":"c1","command":"show","presentation":"interactive","content":{"type":"card","schema":1,
      "layout":"list","title":"Example list","expires":60,
      "items":[{"label":"First entry","detail":"A detail","ref":"example-reference-0001"},
               {"label":"An entry that cannot be chosen"}],
      "actions":[{"label":"Another list","ref":"example-reference-0002"}]}}'
```

| Key | Value | |
| --- | --- | --- |
| `type` | `"card"` | |
| `schema` | `1` | required; another whole number is `unsupported` |
| `layout` | one of the seven below | required; another name in `a-z 0-9 _` is `unsupported` |
| `title` | 1..200 characters | required |
| `summary` | 1..500 characters | optional, under the title; required when `state` is not `ready` |
| `state` | `ready` (default), `empty`, `offline`, `error` | all but `ready` show `summary` in place of items, and `items` must be absent or `[]` |
| `items` | a list, at most 24 (`poster_grid` and `comparison`: 12) | at least 1 when `state` is `ready` |
| `page_size` | 1..8 | how many items a page has; default 1 for `text`, 8 for `chart`, 6 for the others |
| `expires` | 5..3600 seconds | required when anything on the card has a `ref` |
| `actions` | 0..4 of `{"label", "ref"}`, `label` 1..40 characters | buttons under the items |
| `columns` | 2..4 texts of 1..64 characters | `comparison` only, required there |
| `unit` | 1..16 characters | `chart` only, optional |

A `ref` is 22 characters of `A-Z a-z 0-9 _ -`.

| Layout | An item (`?`: optional; the numbers are characters) | How it is shown |
| --- | --- | --- |
| `text` | `text` 1..600 | paragraphs |
| `key_value` | `label` 1..64, `value` 1..120, `unit`? 1..16 | rows of a label and its value |
| `list` | `label` 1..120, `detail`? 1..160, `ref`? | rows, the detail under the label |
| `steps` | `text` 1..400, `detail`? 1..160 | rows, numbered through all pages |
| `poster_grid` | `label` 1..120, `detail`? 1..80, `image`? (a URL), `ref`? | tiles, a picture over its texts |
| `chart` | `label` 1..32, `value` (a number from -1e308 to 1e308) | the label, a bar and the number with the card's `unit` |
| `comparison` | `label` 1..64, `values`: a text of 0..64 for each of `columns` | a table with the names of the columns above every page |

- A `key_value` card of at most six rows, without `summary` and `actions`, looks like a sensor card and
  shows all its rows at once, whatever its `page_size`. With more than six rows, a summary or buttons it
  has pages like the other layouts.
- The bars of a chart are as long as their numbers are large, compared with the largest on the whole
  card, whatever its sign; negative ones have another colour. The numbers are written with at most three
  decimals, very small and very large ones as `1.5e-07` and `1.5e+20`. Neither a digit nor a part of the
  unit is ever cut off. A number that is too long for its card is written with fewer decimals; then all
  bars of the chart get shorter, so that it keeps three digits, as `-1.23e+11`, and its unit. Only when
  they are as short as they get does it have fewer digits, as many as fit, and last there is an ellipsis
  in the place of the unit. Where two different numbers would look the same, those with an exponent have
  more digits if there is room.
- The text of a comparison gets somewhat smaller before a word does not fit in its column, and is broken
  only between words.
- Texts that do not fit are cut with an ellipsis, in a comparison after a whole word unless even the first
  has no room.

Cards are checked strictly. First `schema` and `layout`, then the size, then everything else; what is
wrong is `invalid_request`, but for the two cases of `unsupported` above:

- An unknown key anywhere is refused.
- Every text is a string (a number is not taken for one, not even in a `value` of `key_value`), without
  control characters (a newline is one), and is shown as it is, never as markup. Lengths count
  Unicode characters: an emoji of one code point is one.
- Whole numbers may be written `1` or `1.0`. `true` and `false` are not numbers, and a number that no
  double can hold (`1e999`) is refused.
- The whole `content` is at most 12000 bytes, counted as compact JSON in UTF-8, in which a whole number
  below 2^53 counts its digits (and its sign) and any other number 24 bytes.

A card is refused with `locked` while the session is locked, and locking dismisses one that is shown or
waits. It takes the sound as any other content does: only full screen, and not with `pause_media: false`.

#### How long a card stays

`expires` counts from the moment the card is accepted and never pauses: not while the card is expanded,
waits in the queue or below another overlay, or waits for the bridge, and not while the computer sleeps.
`duration` counts as for every overlay, and pauses while the card is expanded or not on screen. The card
goes with whichever is over first; with `duration` 0 that is `expires`, and a request without a `duration`
has the `default_duration` setting. The reason is `timeout` in both cases. A `show` with the card's `key`
starts both anew, with the values of the new request.

#### Pictures

The `image` of a `poster_grid` item is an `http` or `https` URL of at most 1024 ASCII characters (any other
character has to be percent-encoded), without a user name or password. A malformed one is
`invalid_request`. One that is well formed but not from an origin in `trusted_origins`, or whose picture
does not come, leaves a tile with the texts alone; the card is shown all the same, and nothing on it says
why.

Glance fetches the pictures of a page when it is shown, each once, at most four at a time. Those that still
wait when the page is turned are fetched all the same, before the ones of the next page. A picture is
JPEG, PNG or WebP (WebP where Qt has the plugin for it; of an animation the first frame), at most 256 KiB
and 4096 pixels on a side and 8000000 pixels in all, as a JPEG of at most 32 scans (a usual progressive one
has about ten), and has to arrive within 2 seconds. Redirects are not followed, not even to a trusted
origin. See [security.md](security.md#pictures-on-cards).

#### Keys on a card

A passive card shows its first page and takes no keys. An interactive or fullscreen one (also one that was
expanded) has one thing in focus: first the items of the page that have a `ref`, in their order, then the
buttons. Items without a `ref` are passed over. Right and Down go to the next, Left and Up to the previous
one, and past the last or the first they turn the page. On a page where nothing can be chosen the
page itself has the focus, and the arrow keys turn the pages. A card of several pages says at its bottom
which one this is ("2 / 3"). Back works as on every overlay: it shrinks an expanded card and closes one
that was shown interactive or fullscreen.

A `show` with the card's `key` keeps the focus on the item with the same `ref`, wherever it is now, or on
the button with the same place and label; otherwise it starts on the first page, at the first thing that can
be chosen there. When the page itself had the focus, the new card has the same layout and nothing can be
chosen on that page of it either, it stays on that page (or on its last one, when it has fewer).

For a screen reader every item is one row that says all its texts: in a comparison each value with the
name of its column, in a chart the number with every digit the card gave, its sign and its unit. The
title, the page, the buttons, the focus and the sentence about a choice that the bridge did not accept
are there too.

#### Choosing

OK on an item or a button hands its `ref` to the bridge (`Glance` on
`org.bigscreen.Bridge.Requests`), with a fresh `request_id` for every press:

```json
{"request_id": "00000000-0000-4000-8000-000000000001", "command": "select",
 "arguments": {"overlay_id": "3fa1-4", "ref": "example-reference-0001"}}
```

- One press is one request, however long OK is held, and further presses do nothing until the first is
  answered.
- When the bridge answers `delivered`, the card is dismissed with the reason `user`. All that
  Glance knows then is that the bridge accepted the choice, not that Home Assistant received it or that
  anything came of it.
- On any other answer, without a bridge, or when no answer comes within 1.5 seconds, the card and the focus
  stay, and the bottom of the card says "Home Assistant did not answer" until the next press. That press
  is a new choice with a new `request_id`.
- Nothing is sent once `expires` has passed, or while a replaced card is still on screen because its new
  content waits for the bridge.

A `ref` never appears in `get_state`, in an overlay event or in the log.

### Until dismissed

`duration: 0` (`--duration 0`) keeps an overlay, except a card with `expires` ([Cards](#cards)), until
it is dismissed: `dismiss` (by `overlay_id` or `key`), a `show` with its `key` that replaces it,
`dismiss` with `all`, or Back while it has the keyboard (Back reaches Glance only while an overlay is
interactive or fullscreen; a passive overlay takes no keys). Locking the session dismisses it. A
camera that shows no picture for two minutes while all its sources keep failing gives up, and its
overlay is dismissed with the reason `error`, also when it was shown until dismissed.

`expand`, `minimize` and `dismiss` take `key` instead of `overlay_id` (not both): the overlay that
was shown with that `key`. An unknown key answers `not_found`; `expand` and `minimize` of an
overlay that waits in the queue answer `not_found` too, while `dismiss` removes it from the queue.

### Full screen and the sound

Before an overlay goes full screen, Glance asks Bigscreen Bridge to pause what is playing and to have
it let go of the television's sound output (a film with Dolby Atmos can otherwise keep it), and waits
for the answer, at most 4.5 seconds. When the overlay closes, or shrinks to a passive card in its
corner, what was playing goes on, unless another overlay still keeps it paused (see "One full-screen
overlay over another"); what someone had paused stays paused. `pause_media: false` opts out:
nothing is paused then. The TV controls never pause anything, and an interactive or passive overlay
does not either. Without the bridge Glance carries on without asking.

When the bridge refuses because it is busy, the overlay is shown all the same and nothing is paused.
Glance does not ask again on its own account, neither when another overlay covered that one and went
nor when it comes back after an interruption; only a new request asks once more: expanding the card
again, or a `show` with its `key` that changes `pause_media`. When the bridge does not answer in time,
the overlay is shown without waiting longer and is not asked for again while it is there; an answer
that still comes is used, so playback may pause a moment after the overlay appeared, and what such a
call paused may go on only when the answer has come or the overlay has closed.

Closing or dismissing an overlay does not wait for that answer: it leaves the screen at once. An
overlay that another one interrupts stays on screen until the other is ready to take its place, but
`get_state` and the overlay events name the other from the moment it is accepted: `dismiss` without an
id closes that one, also while it is not on screen yet. Back closes what is on screen. The
`duration` of an overlay that has to wait starts when it is on screen; until then its `expires_at` is
`null`, or for a card with `expires` ([Cards](#how-long-a-card-stays)) the time at which that is over.

`get_state` has `interruption` (whether the bridge holds something for Glance) and `sound`: `free`,
`busy` (a player did not confirm that it let go) or `unknown` (a player or the bridge cannot tell)
while the sound was taken, otherwise `null`.

### One full-screen overlay over another

A `show` with `presentation` `fullscreen` and a higher `priority` than the full-screen overlay on
screen interrupts it, also one a person opened: a doorbell over a card someone reads. The interrupted
overlay waits below it (`hidden`, `preempted`), and comes back with the time it had left when the one
above is closed with Back, runs out or is dismissed. A card comes back on the page and with the focus it
had, but at its beginning when another card was shown meanwhile; its `expires` goes on while it waits, and
when that passes it is dismissed where it waits. At most four wait like this; a fifth interruption queues
instead. An equal or lower `priority`, and anything that is not full screen, waits until a person
closes what they opened. What was playing stays paused for as long as the overlay on screen or a
full-screen one below it pauses it, also below a passive overlay. The TV controls, an overlay with
`pause_media: false` or an interactive one that shrank from full screen do not pause anything
themselves, but what was already paused then stays paused until they close too.

### Overlay events

`OverlayEvent(s event)` tells what happened to an overlay, as a JSON object, just before the
`StateChanged()` of the same change:

```json
{"event": "dismissed", "overlay_id": "3fa1-4", "key": "doorbell", "content_type": "camera",
 "presentation": "passive", "camera": "camera.front_door", "cameras": ["camera.front_door"],
 "experience": null, "reason": "timeout"}
```

| `event` | When |
| --- | --- |
| `shown` | it came on screen: new, or next from the queue |
| `updated` | a `show` with its `key` replaced its content in place (the same `overlay_id`) |
| `expanded` | its presentation grew (passive to fullscreen with `expand`) |
| `minimized` | its presentation shrank back (`minimize`, Back, `toggle`) |
| `hidden` | an overlay of higher priority was accepted in its place; it waits at the head of the queue (`reason` `preempted`), and leaves the screen once the other is ready |
| `dismissed` | it is gone, from the screen or from the queue |

`reason` (only for `dismissed` and `hidden`, otherwise `null`): `timeout` (its duration or its
`expires` ran out), `user` (Back, a choice on a card that the bridge accepted, or a command from a person:
the remote, voice, the command line, the quick menu, the end of a video), `command` (a command from an
automation through Bigscreen Bridge), `locked` (the session was locked), `error` (its camera gave up),
`preempted`. Every field is always present, `null` when it does not apply; `presentation` is the one
after the event (for `dismissed`, the last one it had), `camera` is the entity of a single camera and
`cameras` every camera entity shown.

`get_state` also has `last_dismissed`: `null`, or the last `dismissed` event with `at` (UTC
seconds), so a client that connects later can tell why the last overlay went away; and `features`, by
which a client tells this Glance from an older one:

| `features` | What this Glance has |
| --- | --- |
| `key_targets` | `key` on `expand`, `minimize` and `dismiss` |
| `overlay_events` | the `OverlayEvent` signal and `last_dismissed` |
| `sound_takeover` | the taking of the sound (above), and `sound` |
| `cards` | the content type `card` ([Cards](#cards)) |
| `card_select` | choosing on a card ([Choosing](#choosing)) |

`card_schema` (`1`) and `card_layouts` (`["text", "key_value", "list", "poster_grid", "chart",
"comparison", "steps"]`) say which cards it takes.

A second interface on the same object, `org.bigscreen.Glance.Local`, has two methods.
`OpenSettings()` shows the settings window (or raises it), and answers the error
`org.bigscreen.Glance.Error.Locked` while the session is locked; `plasma-glance settings` calls
it. `CloseSettings()` closes the window and does nothing when it is not open; `plasma-glance
settings --close` calls it. The bridge forwards neither.
