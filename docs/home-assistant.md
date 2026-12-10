# Home Assistant and the remote

## Show a camera on the television

Home Assistant sends a camera as short-lived addresses on its own server, so Glance has to trust
that server once. Nothing is trusted unless someone allows it on the television.

1. In Home Assistant, pick a camera in the television's **Camera on screen** select (or call
   `bigscreen_bridge.show_overlay` with `camera_entity`).
2. The first time, Glance refuses it because Home Assistant's address is not trusted yet. Home
   Assistant says "The television does not trust <address> yet", and the television shows a short
   card: "Camera blocked. Open Glance Settings to allow <address>." (at most once per address in
   ten minutes, and never while the session is locked).
3. On the television open **Glance Settings** and go to **Sources**. The first row reads
   **Allow Home Assistant at <address>**. Press OK: a question opens with **Cancel** selected.
   Press Down to **Allow** and OK. The address is added to **Trusted origins** through the same
   checks as one typed in, and the row goes away. **Forget this request** drops it without trusting
   it.
4. Pick the camera again in Home Assistant. It shows in the corner for the default time (Overlays,
   **Shown for**); **Expand overlay** makes it fullscreen and choosing **None** closes it.

A camera card has the camera's own shape (a square camera shows whole in a square card). For a
doorbell, show the camera with a `key` and `duration` 0: it stays until an automation dismisses it
by that key (or someone presses Back while it is expanded), and Glance's `OverlayEvent` signal tells
when it is shown, expanded, minimized and dismissed, and why
([commands.md](commands.md#overlay-events)).

Glance remembers only the last refused address, only in memory (a restart forgets it), and only
from camera requests; it never trusts it by itself. The status card's **Trusted origins** reads
"None, 1 to allow" (or "2, 1 to allow") while one waits. Typing the address under **Trusted
origins** (for example `http://homeassistant.local:8123`, the address set as **Home Assistant
address for the television** in the integration) does the same.

## Home Assistant actions

The integration adds actions in the `bigscreen_bridge` domain: `show_overlay`, `open_experience`,
`expand_overlay`, `minimize_overlay` and `dismiss_overlay`. Each targets one or more Bigscreen
devices and passes a Glance request ([commands.md](commands.md)) to the television. For a camera,
the integration turns `camera_entity` into signed addresses that the television can reach, so
Glance never needs a Home Assistant token. Home Assistant's own address must be in Glance's
`trusted_origins` ([settings.md](settings.md)); see above for allowing it with the remote.

In the examples `living_room_tv` stands for the television's device id.

Doorbell camera in a corner when someone rings, expandable with the remote:

```yaml
automation:
  - alias: Doorbell on the television
    triggers:
      - trigger: state
        entity_id: binary_sensor.doorbell
        to: "on"
    actions:
      - action: bigscreen_bridge.show_overlay
        target:
          device_id: living_room_tv
        data:
          camera_entity: camera.front_door
          title: Front door
          position: top_right
          duration: 60
          priority: 80
          key: doorbell
```

A notification:

```yaml
- action: bigscreen_bridge.show_overlay
  target:
    device_id: living_room_tv
  data:
    notification:
      title: Washing machine
      message: The wash is done
      icon: dialog-information
```

The TV controls, fullscreen:

```yaml
- action: bigscreen_bridge.open_experience
  target:
    device_id: living_room_tv
  data:
    experience: tv-controls
```

Close whatever Glance shows:

```yaml
- action: bigscreen_bridge.dismiss_overlay
  target:
    device_id: living_room_tv
  data:
    all: true
```

## Remote buttons

Bigscreen Remote calls Glance with its `dbus` action. `{id}` is replaced by a new id on every
press, which Glance needs to tell two presses apart. In `~/.config/bigscreen-remote/config.toml`:

```toml
# Open the TV controls with a spare button.
[buttons.controls]
key = "KEY_COMPOSE"
global = { tap = { dbus = { service = "org.bigscreen.Glance", path = "/org/bigscreen/Glance", interface = "org.bigscreen.Glance", method = "Execute", args = ['{"id": "{id}", "command": "open", "experience": "tv-controls"}'] } } }
```

One button that expands a corner overlay and shrinks it again, and does what it always did when
Glance shows nothing:

```toml
[state.glance]
service = "org.bigscreen.Glance"
path = "/org/bigscreen/Glance"
interface = "org.bigscreen.Glance"
property = "State"

[buttons.info]
key = "KEY_INFO"
when = [
    { state = "glance", equals = "passive", tap = { dbus = { service = "org.bigscreen.Glance", path = "/org/bigscreen/Glance", interface = "org.bigscreen.Glance", method = "Execute", args = ['{"id": "{id}", "command": "expand"}'] } } },
    { state = "glance", equals = "fullscreen", tap = { dbus = { service = "org.bigscreen.Glance", path = "/org/bigscreen/Glance", interface = "org.bigscreen.Glance", method = "Execute", args = ['{"id": "{id}", "command": "minimize"}'] } } },
]
```

The remote's settings app also offers these as ready-made actions (Glance expand, minimize,
dismiss, toggle and open TV controls).
