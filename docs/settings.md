# Settings

Glance reads `~/.config/plasma-glance/settings.json` (under `$XDG_CONFIG_HOME` when that is set).
The file is optional; every setting has a default. Glance notices when the file is saved and uses
the new settings at once; no restart is needed. The installer never writes this file.

```json
{
  "trusted_origins": ["https://ha.example:8123", "http://192.0.2.10:8123"],
  "overscan": 0.05,
  "motion": "full",
  "cameras": ["camera.front_door", "camera.garden"]
}
```

| Key | Default | Meaning |
| --- | --- | --- |
| `trusted_origins` | `[]` | The origins (`scheme://host:port`, nothing after it) that pictures, videos, camera streams and dashboards may come from. With none, only notifications, sensor cards and the TV controls work. At most 32. |
| `overscan` | `0.05` | The margin kept free on every edge, as a fraction of the screen, 0 to 0.15. |
| `motion` | `"full"` | Animations: `full`, `reduced` (shorter) or `none`. |
| `cameras` | `[]` | Camera entities (`camera.<name>`) offered as buttons in the TV controls. At most 12. |

An origin is compared after normalisation: lower case, with the default port filled in, so
`https://HA.example` and `https://ha.example:443` are the same origin.

A wrong entry does not stop Glance: it is ignored, the rest of the file is used, and the reason is
written to the service's log (`journalctl --user -u plasma-glance`). An unknown key is ignored the
same way. A file larger than 64 KiB or that is not a JSON object is ignored as a whole.
