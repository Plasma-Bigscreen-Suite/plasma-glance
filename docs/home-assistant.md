# Home Assistant and the remote

## Home Assistant actions

> These actions arrive with the extension of the Bigscreen Bridge integration
> (`ha-bigscreen-bridge`) and are not available yet. The examples show the shape the suite's
> contracts (section 7) define; the field names may still change when the integration is released.

The integration adds actions in the `bigscreen_bridge` domain: `show_overlay`, `open_experience`,
`expand_overlay`, `minimize_overlay` and `dismiss_overlay`. Each targets one or more Bigscreen
devices and passes a Glance request ([commands.md](commands.md)) to the television. For a camera,
the integration turns `camera_entity` into signed addresses that the television can reach, so
Glance never needs a Home Assistant token. Home Assistant's own address must be in Glance's
`trusted_origins` ([settings.md](settings.md)).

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
          content:
            type: camera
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
    content:
      type: notification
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
