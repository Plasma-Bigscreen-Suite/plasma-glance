"""On a television with systemd nothing changed when Glance learned to live without it. The files
an install leaves (the units, the timer, the D-Bus activation file, the desktop entries, the links)
and every systemctl call, in order, are compared with a recording of release 0.7.0's own scripts,
tests/fixtures/systemd-0.7.0.json. It was made with

    git worktree add /tmp/glance-0.7.0 v0.7.0
    python3 tests/portable/test_systemd_unchanged.py --record /tmp/glance-0.7.0/packaging

and is not made again: a change here is a change on every television."""

from __future__ import annotations

import json
import os
import shutil
import sys
import unittest
from pathlib import Path

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).parent))
from stubs import SOURCE, Television, write  # noqa: E402

RECORDING = SOURCE / "tests/fixtures/systemd-0.7.0.json"
# The one new call: a first install asks whether the user manager answers. It changes nothing.
QUESTION = "systemctl --user show-environment"
# The one call more when an update goes back: starts by hand count for the unit's limit
# too, and a release that ended again and again must not keep the one before from starting.
RESET = "systemctl --user reset-failed plasma-glance.service"
RESTART = "systemctl --user restart plasma-glance.service"
# An update asks whether the nightly update is switched off, and then leaves it off. 0.7.0 turned it
# on again with every release. The recording switches it off in "upgrade without automatic updates".
ASKS = "systemctl --user is-enabled plasma-glance-update.timer"
TURN_ON = "systemctl --user enable --now plasma-glance-update.timer"
ASKED = {"install again", "upgrade", "update", "update to the staged release", "update that fails"}
STAYS_OFF = {"update", "update to the staged release", "update that fails"}
GET = ".local/share/plasma-glance/get.sh"
# The one new file, in Glance's own folder: what this release needs, for the suite's `doctor`.
NEEDS = ".local/share/plasma-glance/requirements.json"


def life(tv: Television) -> dict[str, dict]:
    """A television's life with Glance: what each step printed, called and left."""
    steps: dict[str, dict] = {}

    def step(name: str, path: Path, *arguments: str, **extra: str) -> None:
        done = tv.run(path, *arguments, **extra)
        looks = ("uname", "ldconfig", "sha256sum")  # questions about the system that change nothing
        calls = [line for line in tv.logged() if not line.startswith(looks)]
        files = tv.installed()
        # The updater's own script is a program of the release, like those below releases/.
        if files.get(GET) == (tv.packaging / "get.sh").read_text():
            files[GET] = "the release's"
        steps[name] = {
            "exit": done.returncode,
            "printed": (done.stdout + done.stderr).replace(str(tv.root), "@ROOT@").splitlines(),
            "calls": [line.replace(str(tv.root), "@ROOT@") for line in calls],
            "files": files,
        }

    installer = tv.release("1.0.0")
    step("install", installer)
    write(tv.home / ".config/plasma-glance/settings.json", '{"text_scale": 1.2}\n')
    step("install again", installer)
    step("upgrade", tv.release("1.1.0"))
    step("upgrade without automatic updates", tv.release("1.2.0"), "--no-auto-update")
    step("update", tv.release("1.3.0"), "--update")
    step("update while busy", tv.release("1.4.0"), "--update", STUB_GLANCE_STATE="fullscreen")
    staged = tv.data / "releases/1.4.0/share/plasma-glance/install.sh"
    step("update to the staged release", staged, "--update", STUB_GLANCE_STATE="idle")
    step("update that fails", tv.release("1.5.0"), "--update", STUB_STATE="down")
    step("install without starting", tv.release("1.6.0"), "--no-start")
    # By hand, to the release before: its own installer.
    step("go back", tv.data / "releases/1.4.0/share/plasma-glance/install.sh", "--no-auto-update")
    step("uninstall", tv.data / "current/share/plasma-glance/install.sh", "--uninstall")
    return steps


def record(packaging: Path) -> None:
    tv = Television(packaging)
    if sys.platform == "darwin":
        # BSD's mv has no -T; the old scripts need it.
        (tv.path / "mv").unlink()
        python = shutil.which("python3")
        code = "import os,sys; a=[x for x in sys.argv[1:] if x != chr(45)+chr(84)]; os.replace(*a)"
        write(tv.path / "mv", f"#!/bin/sh\nexec {python} -c '{code}' \"$@\"\n", 0o755)
    RECORDING.write_text(json.dumps(life(tv), indent=1, sort_keys=True) + "\n")
    tv.close()


class SystemdUnchanged(unittest.TestCase):
    maxDiff = None

    def setUp(self) -> None:
        self.recorded = json.loads(RECORDING.read_text())
        self.tv = Television()
        self.addCleanup(self.tv.close)

    def test_the_same_files_calls_and_words_as_release_0_7_0(self) -> None:
        now = life(self.tv)
        first = now["install"]["calls"]
        self.assertEqual(first.count(QUESTION), 1)
        first.remove(QUESTION)
        self.assertEqual(list(now), sorted(self.recorded, key=list(now).index))
        for step, before in self.recorded.items():
            with self.subTest(step):
                needs = now[step]["files"].pop(NEEDS, None)
                self.assertEqual(needs is None, step == "uninstall")
                calls = now[step]["calls"]
                if step == "update that fails":
                    self.assertEqual(calls.count(RESET), 1)
                    self.assertEqual(calls[calls.index(RESET) + 1], RESTART)
                    calls.remove(RESET)
                self.assertEqual(calls.count(ASKS), step in ASKED)
                if step in ASKED:
                    calls.remove(ASKS)
                if step in STAYS_OFF:
                    self.assertEqual(before["calls"].count(TURN_ON), 1)
                    before["calls"].remove(TURN_ON)
                self.assertEqual(now[step], before)

    def test_a_reset_that_fails_ends_nothing(self) -> None:
        self.tv.run(self.tv.release("1.0.0"))
        (self.tv.path / "systemctl").unlink()
        write(self.tv.path / "systemctl", '#!/bin/sh\necho "systemctl $*" >>"$STUB_LOG"\n'
              'case "$*" in *reset-failed*) echo no such unit >&2; exit 1 ;; esac\n', 0o755)
        done = self.tv.run(self.tv.release("1.1.0"), "--update", STUB_STATE="down")
        self.assertEqual((done.returncode, done.stderr), (1, "Plasma Glance 1.1.0 did not come up; going back to 1.0.0.\n"))
        self.assertEqual(self.tv.logged("systemctl")[-2:], [RESET, RESTART])
        self.assertEqual(self.tv.current, "1.0.0")

    def test_the_recording_is_of_a_television(self) -> None:
        # So that an empty recording cannot pass for "the same".
        files = self.recorded["install"]["files"]
        for name in ("plasma-glance.service", "plasma-glance-update.service", "plasma-glance-update.timer"):
            self.assertIn("[Unit]", files[f".config/systemd/user/{name}"])
        self.assertIn("SystemdService=", files[".local/share/dbus-1/services/org.bigscreen.Glance.service"])
        self.assertIn("systemctl --user restart plasma-glance.service", self.recorded["update"]["calls"])
        self.assertNotIn("systemctl", "".join(self.recorded["update while busy"]["calls"]))
        self.assertEqual([step["exit"] for step in self.recorded.values()].count(0), len(self.recorded) - 2)


if __name__ == "__main__":
    if sys.argv[1:2] == ["--record"]:
        record(Path(os.path.abspath(sys.argv[2])))
    else:
        unittest.main()
