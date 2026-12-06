# plasma-glance:// links

The installer registers `plasma-glance` as the handler of `plasma-glance://` links
(`~/.local/share/applications/plasma-glance-url.desktop`). A link is the command line written as a
URL: the command is the host, each option is a query parameter.

```
plasma-glance://show?notify=Doorbell&message=Someone%20is%20at%20the%20door
plasma-glance://show?camera=camera.front_door&mode=interactive
plasma-glance://open?experience=tv-controls
plasma-glance://dismiss?all=true
plasma-glance:toggle
```

To try one from a terminal: `xdg-open 'plasma-glance://open?experience=tv-controls'`, or pass it
to the command directly: `plasma-glance 'plasma-glance://open?experience=tv-controls'`.

## Rules

- Commands: `show`, `open`, `expand`, `minimize`, `dismiss`, `toggle`, `state`. A link cannot run
  `update` or `version`.
- The options are those of the command line ([commands.md](commands.md)), with the same checks.
  Names are plain lower-case words; each may appear once. `all` takes only the value `true`.
- Values are percent-encoded (`%20` for a space).
- At most 2048 characters. No user name, password, port or `#fragment`; nothing after the command
  in the path.
- A link is never more powerful than the D-Bus call it becomes: Glance applies the same checks
  (trusted origins, the lock, the queue) as to any other request.

A wrong link prints the reason and the usage text on standard error and exits with status 2.
