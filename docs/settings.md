# Settings

## On the television

Open **Glance Settings** from the application list, or run `plasma-glance settings`. The window is
made for the remote and needs six keys: Up, Down, Left, Right, OK and Back.

- On top, a status card: Glance's version, that the service runs, whether Bigscreen Bridge is
  connected (and whether it can resolve Home Assistant cameras), how many origins are trusted, and
  what Glance shows now.
- On the left, the sections. Up and Down choose one, OK or Right opens it, Back closes the window.
- On the right, the section's rows. Up and Down move. On a value, Left and Right change it at once
  (held down, a number moves faster); OK flips a switch or opens the list of all values, whose
  first entry puts the default back. On a list, OK opens it. Back (or Left on a list or an action)
  returns to the sections.
- A list (trusted origins, cameras) has "Add…" first, then its entries, then "Remove all". "Add…"
  opens the text entry (below). OK on an entry removes it, after a confirmation.
- Anything that removes or resets asks first, with **Cancel** selected.
- When a camera was refused because its origin is not trusted, **Sources** starts with a row
  **Allow Home Assistant at <origin>**. OK asks first, with **Cancel** selected; **Allow** adds the
  origin to `trusted_origins` (through the same checks as one typed in), **Forget this request**
  drops it. Only the last refused origin is offered, and only until Glance restarts. The status
  card then reads "None, 1 to allow" (or "2, 1 to allow").
- The bar at the bottom says what the keys do on the focused row, and the value's default.
- For the Overlays and Appearance sections, a preview shows where a notification appears, at
  which text size, with the margin, animated as the Animations setting says.

### The text entry

The text entry has the text field and, under it, **Save** and **Cancel**.

- The field has the focus when the entry opens, and the on-screen keyboard stays closed: a keyboard
  plugged into the television types straight into the field.
- OK on the field opens the on-screen keyboard; Back closes it again and stays in the entry. While
  it is open, the entry, the message line and the hint bar move above it.
- Down (or Tab) goes to the buttons, Left and Right move between them, Up returns to the field. OK
  on Save adds the text; a text Glance refuses is explained on the message line and the entry
  stays open. Cancel, or Back, leaves without adding anything.
- On the field, Left and Right move the caret and Backspace deletes; they never leave the field.
- Enter (on a keyboard or on the on-screen keyboard) saves once the text has changed since the
  field got the focus (or since the last refusal); on an unchanged text it opens or closes the
  on-screen keyboard, like OK. A remote's OK arrives as Enter or as Select, so the same button
  opens the keyboard on a fresh field and saves what was typed. Escape closes the on-screen keyboard
  first, then leaves.
- While the on-screen keyboard is open, a remote's arrows and OK move and press its keys; its own
  Enter saves.

Every change is saved at once into `settings.json` and used at once: by the next request, the
next overlay shown and the TV controls; the window itself follows the animation and margin
settings. The window opens only when the session is unlocked, and closes when it locks. Only one
window is open at a time; opening it again brings it to the front. `plasma-glance settings --close` closes it from
outside.

Nothing in the window is cut short at any edge margin (0 to 15 %): explanations, values and list
entries wrap and their rows grow, a long value moves under its explanation, and the focused row is
always whole on screen. At large margins the gaps between the sections shrink first, then the
sections themselves. A value Glance does not know yet reads "Unknown", with a line saying why.

| Section | Row | Setting | Values |
| --- | --- | --- | --- |
| Overlays | Position | `default_position` | Top right (default), Top left, Bottom right, Bottom left, Centre |
| Overlays | Shown for | `default_duration` | Until dismissed, 5 s to 1 h; default 30 s |
| Overlays | Pause when expanded | `default_pause_media` | On (default), Off |
| Appearance | Animations | `motion` | Full (default), Reduced, None |
| Appearance | Edge margin | `overscan` | 0 to 15 %, default 5 % |
| Appearance | Text size | `text_scale` | 80 % to 150 %, default 100 % |
| Sources | Allow Home Assistant at … (only while a refused camera origin waits) | `trusted_origins` | Adds that origin after a confirmation |
| Sources | Trusted origins | `trusted_origins` | Up to 32 origins; none by default |
| Sources | TV controls cameras | `cameras` | Up to 12 camera entities; none by default |
| Updates | Nightly update | the `plasma-glance-update.timer` user unit | On (as installed) or Off; Off stops every automatic update |
| Updates | Update now | | Starts `plasma-glance-update.service` once; switches to a staged release at once |
| Try and reset | Show a test notification | | A notification with the current settings |
| Try and reset | Open TV controls | | The TV controls, above the window |
| Try and reset | Reset all settings | | Every setting in `settings.json` back to its default |

The nightly update is switched through the user's systemd (as `systemctl --user enable --now` and
`disable --now` would), or through the suite's command where systemd does not run Glance; without the installed timer the two rows say "Not installed". Updating
restarts Glance when a newer release is installed, which closes the window.

Beside its rows the Updates section shows the installed version ("built here" when it was built on this
computer), the staged release if one is
waiting and why ("waiting until nothing is showing", or "automatic updates are off"), and the time
and result of the last update run, of which the card shows what fits into five lines in all (`update-state.json` has all of
it). When a release is staged, Update now switches to it from its
staged copy straight away (Glance is idle while only this window is open). When updates happen is
described in the README, under Updates.

## The settings file

Glance reads `~/.config/plasma-glance/settings.json` (under `$XDG_CONFIG_HOME` when that is set).
The file is optional; every setting has a default. Glance notices when the file is saved and uses
the new settings at once; no restart is needed. The installer never writes this file; the settings
window does, with only the settings that differ from their defaults, and keeps keys it does not
know.

```json
{
  "trusted_origins": ["https://ha.example:8123", "http://192.0.2.10:8123"],
  "overscan": 0.05,
  "motion": "full",
  "cameras": ["camera.front_door", "camera.garden"],
  "default_position": "bottom_right",
  "default_duration": 15,
  "default_pause_media": false,
  "text_scale": 1.25
}
```

| Key | Default | Meaning |
| --- | --- | --- |
| `trusted_origins` | `[]` | The origins (`scheme://host:port`, nothing after it) that pictures, videos, camera streams and dashboards may come from. With none, only content without them works: notifications, sensor cards, cards (posters without their pictures), timer and weather cards and the TV controls. At most 32. |
| `overscan` | `0.05` | The margin kept free on every edge, as a fraction of the screen, 0 to 0.15. |
| `motion` | `"full"` | Animations: `full`, `reduced` (shorter) or `none`. |
| `cameras` | `[]` | Camera entities (`camera.<name>`) offered as buttons in the TV controls. At most 12. |
| `default_position` | `"top_right"` | Where a `show` appears when the request has no `position`: `top_right`, `top_left`, `bottom_right`, `bottom_left` or `center`. |
| `default_duration` | `30` | How many seconds a `show` stays when the request has no `duration`, 0 to 3600; 0 until dismissed. |
| `default_pause_media` | `true` | Whether a `show` without `pause_media` pauses what is playing, and has it let go of the sound output, when it is shown full screen. A file that says `false` keeps what is playing; so does one with any other value that is not `true`, with a warning. The settings window always writes this key once it was changed there, also when it is On. |
| `text_scale` | `1.0` | A factor on the text of every overlay, 0.8 to 1.5. A notification or sensor card grows with its text. |

The three `default_` settings apply to `show` only; an experience opened with `open` keeps its
own placement and media policy. A request that names `position`, `duration` or `pause_media` is
shown as it says. With the defaults unchanged, Glance behaves exactly as `docs/contracts.md`
section 2 describes.

An origin is compared after normalisation: lower case, with the default port filled in, so
`https://HA.example` and `https://ha.example:443` are the same origin.

A wrong entry does not stop Glance: it is ignored (for `default_pause_media` it means `false`), the rest of the file is used, and the reason is
written to the service's log (`journalctl --user -u plasma-glance`). An unknown key is ignored the
same way, and so are the entries of a list beyond its limit. A file larger than 64 KiB or that is
not a JSON object is ignored as a whole. The settings window checks a value exactly as the file is
checked, but refuses it instead of ignoring it.
