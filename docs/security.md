# Security

Glance shows what it is asked to show, so the questions are who may ask, where content may come
from, and what is left behind.

## Who may ask

Anything that can call `org.bigscreen.Glance` on the logged-in user's session bus. As in the rest
of the suite, the session bus is trusted as that user. No command takes a shell command, a file
path or code, and nothing private (tokens, signed URLs) is returned by `get_state`. Glance listens
on no network port.

## The settings window

The settings window belongs to the same user and asks for nothing more: it changes
`settings.json` through the same checks as the file, and switches the nightly update through the
user's own systemd. It does not open while the session is locked and closes when it locks.
`org.bigscreen.Glance.Local` (which opens it) is not forwarded by the bridge, so Home Assistant
cannot open it or change a setting.

## Trusted origins

Every URL in a request (pictures, videos, camera sources, dashboards) must be `http` or `https`,
at most 2048 characters, without a user name or password, and its origin (scheme, host, port)
must be in `trusted_origins` ([settings.md](settings.md)). Otherwise the request is refused with
`untrusted` (or `invalid_request` for a URL that is not one) before anything is fetched. The list
is empty by default.

When a camera source is refused this way, the reply's `error.origin` names the origin, so Home
Assistant can tell the person which address to allow. Glance keeps that origin (only the last one,
in memory, at most 270 characters, checked like an entry of the list) and offers it in the
settings window, where a person on the television has to confirm it; it is never trusted by
itself, and a request cannot add to the list. A "Camera blocked" card says so on the screen, at
most once per origin in ten minutes, for at most 16 origins in that time, and never while the
session is locked. Pictures, videos and dashboards from untrusted origins are refused without
this.

Pictures, camera snapshots and MJPEG streams are fetched by Glance itself:

- A redirect is followed only to a URL that passes the same checks, at most 3 in a row. A redirect
  anywhere else ends the fetch.
- A picture or snapshot larger than 20 MiB is dropped.
- The bodies of redirects and error answers are never shown.

HLS camera streams and videos are opened by Qt Multimedia. Glance checks the URL it hands over; it
does not see the requests the player makes afterwards (playlists, segments, and any redirects
among them). Put on the trusted list only servers you trust with what they serve.

A dashboard (only in a build with Qt WebEngine, which is unverified) loads only a trusted URL and
refuses navigation to any page outside the trusted origins.

## Home Assistant

Glance holds no Home Assistant token. A camera asked for by entity is resolved by Home Assistant,
through Bigscreen Bridge, into short-lived signed addresses on Home Assistant's own origin, which
must be on the trusted list like any other. When they expire while the camera is still shown,
Glance asks again for the camera on screen, at most 5 times and at most once a minute.

## The lock

Glance reads the lock from `org.freedesktop.ScreenSaver`. When the session locks, everything shown
or queued is dismissed. While it is locked, cameras, cameras grids, pictures, videos, dashboards,
the TV controls, timer and weather cards, sensor cards and notifications with text are refused
with `locked`.

## Logs

The service logs to the user journal (`journalctl --user -u plasma-glance`). At the default level
it writes what happens (started, session locked, which kind of camera source is in use, why a
source failed) and never a URL, a token, an entity name, a title or a message. Debug logging adds
fetched addresses reduced to their origin and plain lower-case path words: no query, fragment,
user name, token, entity or file name.

## Links

`plasma-glance://` links are handled by the `plasma-glance` command, which turns a link into the
same request the command line would make. A link can show, open, expand, minimize, dismiss and
toggle overlays and read the state; it cannot update Glance, and it is checked against the same
trusted origins and lock. A web page that opens such a link can therefore put a notification on
the screen, or a picture from a trusted origin, and nothing more.

## Downloads and updates

`get.sh` and the nightly update download releases from GitHub over HTTPS and check every file
against the release's `SHA256SUMS` before unpacking anything. Nothing runs as root. This protects
against a damaged or truncated download. It does not protect against a compromised release or
GitHub account: `SHA256SUMS` comes from the same place as the files it lists, so the trust placed
in a release is the trust placed in this repository and HTTPS to GitHub.

A new release is checked before it is switched to; if the service does not come up, the previous
release is put back and the failed one is never tried again. A release that had to wait is
switched to later from the copy staged under `~/.local/share/plasma-glance/releases/`, which was
checked against `SHA256SUMS` when it was downloaded; it is not downloaded again. The Glance
service only starts `plasma-glance-update.service` through the user's systemd (on wake from
suspend, and when it becomes idle while a release waits); it listens to logind on the system bus
and calls nothing there.
