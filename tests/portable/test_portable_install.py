"""packaging/get.sh and install.sh where something of a KDE neon television is missing: systemd,
GNU's tools, a program that fits, the tools to build one, a package manager anybody knows.
What an installation on systemd does is in test_systemd_unchanged.py and tst_installer.cpp."""

from __future__ import annotations

import json
import os
import re
import shutil
import subprocess
import sys
import unittest
from pathlib import Path

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).parent))
from stubs import ARM64, GLIBC, PACKAGING, SOURCE, SUITE, TOOLS, Television, elf, write  # noqa: E402

NEEDED = ("cmake", "cxx-compiler", "make", "qt6-base-dev", "qt6-declarative-dev", "qt6-multimedia-dev",
          "qt6-wayland-dev", "layer-shell-qt-dev")
FAMILIES = ("deb", "rpm-fedora", "rpm-suse", "apk", "pacman", "xbps", "portage", "nix")
# The suite's command that says what each of these tests wants.
SAYS = """#!/bin/sh
echo "bigscreen-suite $*" >>"$STUB_LOG"
[ "$2" = status ] || exit 0
{}
"""
SERVICE, TIMER = "plasma-glance.service", "plasma-glance-update.timer"


def asked(tv: Television) -> list[str]:
    """What the suite was asked to do, without the questions."""
    calls = [line.removeprefix("bigscreen-suite service ") for line in tv.logged("bigscreen-suite service")]
    return [call for call in calls if not call.startswith("status")]


class Case(unittest.TestCase):
    systemd = False

    def setUp(self) -> None:
        self.tv = Television(systemd=self.systemd)
        self.addCleanup(self.tv.close)

    def ok(self, done: subprocess.CompletedProcess, code: int = 0) -> str:
        self.assertEqual(done.returncode, code, done.stdout + done.stderr)
        self.assertEqual(self.tv.logged("SUDO"), [])
        return done.stdout + done.stderr

    def staged(self, version: str) -> Path:
        """The installer of a release that an update put beside the running one and could not switch to."""
        self.ok(self.update(version, STUB_SHOWS="fullscreen", STUB_GLANCE_STATE="fullscreen"), 75)
        return self.tv.data / f"releases/{version}/share/plasma-glance/install.sh"

    def update(self, version: str, **extra: str) -> subprocess.CompletedProcess:
        """As get.sh runs the installer for the updater."""
        report = self.tv.root / "report"
        report.write_text("")
        return self.tv.run(self.tv.release(version), "--source-tarball", str(self.tv.source(version)), "--update",
                           PLASMA_GLANCE_REPORT=str(report), **extra)

    def reported(self) -> str:
        return (self.tv.root / "report").read_text()

    def described(self) -> dict:
        return json.loads((self.tv.data / "services.json").read_text())

    def no_units(self) -> None:
        self.assertFalse(list(self.tv.units.glob("*")) if self.tv.units.exists() else [])
        self.assertFalse((self.tv.home / ".local/share/dbus-1/services/org.bigscreen.Glance.service").exists())
        self.assertEqual(self.tv.logged("systemctl"), [])


class CalledByTheSuite(Case):
    """BIGSCREEN_SERVICE_BACKEND: the suite starts what services.json says (contracts.md, 19)."""

    systemd = True  # its systemctl must not be used all the same

    def test_it_describes_the_services_and_starts_nothing(self) -> None:
        self.tv.suite()
        for backend in ("xdg-supervisor", "runit-user", "dinit-user", "one-of-tomorrow"):
            self.ok(self.tv.run(self.tv.release("1.0.0"), BIGSCREEN_SERVICE_BACKEND=backend))
            self.no_units()
            self.assertEqual(asked(self.tv), [])
        service, update = self.described()["services"]
        data = str(self.tv.data)
        self.assertEqual(self.described()["schema"], 1)
        self.assertEqual(service["name"], "plasma-glance")
        self.assertEqual(service["program"][-1], f"{data}/current/bin/plasma-glance-service")
        self.assertEqual(update["name"], "plasma-glance-update")
        self.assertEqual(update["program"], [f"{data}/current/bin/plasma-glance", "update"])
        self.assertTrue((self.tv.home / ".local/share/applications/plasma-glance.desktop").exists())
        self.assertFalse((self.tv.data / "services.json.new").exists())

    def test_what_it_needs_is_what_the_release_in_use_says(self) -> None:
        needs = self.tv.data / "requirements.json"
        self.ok(self.tv.run(self.tv.release("1.0.0"), BIGSCREEN_SERVICE_BACKEND="xdg-supervisor"))
        self.assertEqual(needs.read_text(), (PACKAGING / "requirements.json").read_text())
        self.assertEqual(json.loads(needs.read_text())["component"], "plasma-glance")
        # One that is only staged says nothing yet, and going back to a release without it takes it away.
        script = self.staged("2.0.0")
        write(script.parent / "requirements.json", "{}")
        self.assertNotEqual(needs.read_text(), "{}")
        self.ok(self.tv.run(script, BIGSCREEN_SERVICE_BACKEND="none"))
        self.assertEqual(needs.read_text(), "{}")
        (self.tv.data / "releases/1.0.0/share/plasma-glance/requirements.json").unlink()
        self.ok(self.tv.run(self.tv.data / "releases/1.0.0/share/plasma-glance/install.sh",
                            BIGSCREEN_SERVICE_BACKEND="none"))
        self.assertFalse(needs.exists())

    def test_the_description_says_what_the_units_say(self) -> None:
        self.ok(self.tv.run(self.tv.release("1.0.0"), BIGSCREEN_SERVICE_BACKEND="xdg-supervisor"))
        service, update = self.described()["services"]
        unit = (PACKAGING / "systemd/plasma-glance.service.in").read_text()
        environment = dict(pair.split("=", 1) for pair in re.search(r"(?m)^Environment=(.*)$", unit)[1].split())
        self.assertEqual(service["environment"], environment)
        start = re.search(r"(?m)^ExecStart=(.*)$", unit)[1]
        self.assertEqual(service["program"], [start.replace("@DATA@", str(self.tv.data))])
        self.assertEqual(service["bus_name"], re.search(r"(?m)^BusName=(.*)$", unit)[1])
        self.assertEqual(service["description"], re.search(r"(?m)^Description=(.*)$", unit)[1])

        def number(name: str, text: str) -> int:
            value, unit = re.search(rf"(?m)^{name}=(\d+)(min|h|)$", text).groups()
            return int(value) * {"": 1, "min": 60, "h": 3600}[unit]

        self.assertEqual(
            service["restart"],
            {"when": "on-failure", "delay": number("RestartSec", unit),
             "limit": number("StartLimitBurst", unit), "within": number("StartLimitIntervalSec", unit)},
        )
        job = (PACKAGING / "systemd/plasma-glance-update.service.in").read_text()
        self.assertEqual(
            update["restart"],
            {"when": "on-failure", "delay": number("RestartSec", job),
             "limit": number("StartLimitBurst", job), "within": number("StartLimitIntervalSec", job)},
        )
        timer = (PACKAGING / "systemd/plasma-glance-update.timer").read_text()
        at = re.search(r"(?m)^OnCalendar=\*-\*-\* (\d\d:\d\d):00$", timer)[1]
        self.assertEqual(
            update["schedule"],
            {"at": at, "spread": number("RandomizedDelaySec", timer), "after_session": number("OnStartupSec", timer)},
        )

    def test_what_systemd_runs_is_not_taken_from_it(self) -> None:
        """A suite that sees another system than the one that runs the services (a container, su)."""
        self.ok(self.tv.run(self.tv.release("1.0.0")))
        before = self.tv.installed()
        newer = self.tv.release("1.1.0")
        for backend in ("none", "xdg-supervisor", "runit-user"):
            for asked_for in (None, "", "systemd-user", "dinit-user", *(["auto"] if backend == "none" else [])):
                env = {} if asked_for is None else {"BIGSCREEN_SUITE_SERVICE_BACKEND": asked_for}
                with self.subTest(backend=backend, asked=asked_for):
                    said = self.ok(self.tv.run(newer, BIGSCREEN_SERVICE_BACKEND=backend, **env), 1)
                    self.assertIn("systemd runs the services of this installation", said)
                    self.assertIn("Nothing was changed.", said)
                    self.assertIn(f"BIGSCREEN_SUITE_SERVICE_BACKEND={backend} bigscreen-suite install", said)
                    self.assertEqual(self.tv.installed(), before)
                    self.assertEqual(self.tv.logged("systemctl"), [])
        # Nor by the updater.
        staged = self.staged("1.1.0")
        before = self.tv.installed()
        self.ok(self.tv.run(staged, "--update", BIGSCREEN_SERVICE_BACKEND="none"), 1)
        self.assertEqual((self.tv.current, self.tv.installed()), ("1.0.0", before))

    def test_a_move_that_was_asked_for_disables_before_it_removes(self) -> None:
        for backend, asked_for in (("xdg-supervisor", "auto"), ("runit-user", "runit-user"), ("none", "none")):
            with self.subTest(backend):
                self.ok(self.tv.run(self.tv.release("1.0.0")))
                # What the real systemctl makes, and removes with `disable`.
                wants = self.tv.units / "graphical-session.target.wants"
                wants.mkdir()
                (wants / SERVICE).symlink_to(self.tv.units / SERVICE)
                env = {"BIGSCREEN_SERVICE_BACKEND": backend, "BIGSCREEN_SUITE_SERVICE_BACKEND": asked_for}
                # A unit that systemd does not let go of stays, and so does everything else.
                before = self.tv.installed()
                stub = (self.tv.path / "systemctl").readlink()
                (self.tv.path / "systemctl").unlink()
                write(self.tv.path / "systemctl", '#!/bin/sh\ncase "$*" in *disable*) exit 1 ;; esac\n', 0o755)
                said = self.ok(self.tv.run(self.tv.release("1.1.0"), **env), 1)
                self.assertIn(f"could not disable {TIMER}", said)
                self.assertEqual({k: v for k, v in self.tv.installed().items() if "1.1.0" not in k}, before)
                (self.tv.path / "systemctl").unlink()
                (self.tv.path / "systemctl").symlink_to(stub)
                self.ok(self.tv.run(self.tv.release("1.1.0"), **env))
                calls = [c for c in self.tv.logged("systemctl") if "show-environment" not in c]
                self.assertEqual(calls, [f"systemctl --user disable --now {TIMER}",
                                         f"systemctl --user disable --now {SERVICE}",
                                         "systemctl --user daemon-reload"])
                self.tv.log.write_text("")
                self.no_units()
                shutil.rmtree(self.tv.home)
                self.tv.home.mkdir()

    def test_a_move_from_a_systemd_that_is_gone(self) -> None:
        self.ok(self.tv.run(self.tv.release("1.0.0")))
        wants = self.tv.units / "timers.target.wants"
        wants.mkdir()
        (wants / TIMER).symlink_to(self.tv.units / TIMER)
        write(self.tv.units / "mine.service", "[Unit]\n")
        (wants / "mine.service").symlink_to(self.tv.units / "mine.service")
        (self.tv.path / "systemctl").unlink()
        env = {"BIGSCREEN_SERVICE_BACKEND": "xdg-supervisor", "BIGSCREEN_SUITE_SERVICE_BACKEND": "auto"}
        self.ok(self.tv.run(self.tv.release("1.0.0"), **env))
        left = sorted(str(p.relative_to(self.tv.units)) for p in self.tv.units.rglob("*") if not p.is_dir())
        self.assertEqual(left, ["mine.service", "timers.target.wants/mine.service"])

    def test_its_updater_restarts_through_the_suite(self) -> None:
        self.tv.suite()
        env = {"BIGSCREEN_SERVICE_BACKEND": "xdg-supervisor"}
        self.ok(self.tv.run(self.tv.release("1.0.0"), **env))
        said = self.ok(self.update("1.1.0", **env))
        self.assertIn("is installed and running", said)
        self.assertEqual((self.tv.current, self.reported()), ("1.1.0", ""))
        # Not the timer: that is the person's.
        self.assertEqual(asked(self.tv), [f"restart {SERVICE}"])
        self.no_units()
        # A restart that the suite could not make is a failed switch: the release before is back.
        said = self.ok(self.update("1.2.0", STUB_SUITE_FAIL="restart", **env), 1)
        self.assertIn("did not come up; going back to 1.1.0", said)
        self.assertEqual(self.tv.current, "1.1.0")
        self.assertEqual((self.tv.data / "failed-version").read_text(), "1.2.0\n")
        self.assertEqual(asked(self.tv), [f"restart {SERVICE}"] * 2)
        self.assertEqual(self.described()["backend"], "suite")
        (self.tv.home / ".local/bin/bigscreen-suite").unlink()
        said = self.ok(self.update("1.3.0", **env), 1)
        self.assertIn("bigscreen-suite was not found", said)
        self.assertEqual(self.tv.current, "1.1.0")

    def test_an_update_keeps_to_who_runs_the_services(self) -> None:
        """Without the suite's word: a suite that is gone fails the switch, and the release before is back."""
        self.tv.suite()
        self.ok(self.tv.run(self.tv.release("1.0.0"), BIGSCREEN_SERVICE_BACKEND="xdg-supervisor"))
        self.assertEqual(self.described()["backend"], "suite")
        self.ok(self.update("1.1.0"))
        self.assertEqual(asked(self.tv), [f"restart {SERVICE}"])
        (self.tv.home / ".local/bin/bigscreen-suite").unlink()
        self.assertIn("bigscreen-suite was not found", self.ok(self.update("1.2.0"), 1))
        self.assertEqual((self.tv.current, self.described()["backend"]), ("1.1.0", "suite"))
        self.assertEqual(self.tv.logged("systemctl"), [])

    def test_an_update_waits_while_something_is_shown(self) -> None:
        # There is no busctl to ask where systemd is not installed.
        (self.tv.path / "busctl").unlink()
        self.tv.suite()
        env = {"BIGSCREEN_SERVICE_BACKEND": "xdg-supervisor"}
        self.ok(self.tv.run(self.tv.release("1.0.0"), **env))
        for shows in ("fullscreen", "passive", "interactive"):
            self.assertIn("is busy", self.ok(self.update("1.1.0", STUB_SHOWS=shows, **env), 75))
            self.assertEqual((self.tv.current, asked(self.tv)), ("1.0.0", []))
        staged = self.tv.data / "releases/1.1.0/share/plasma-glance/install.sh"
        self.ok(self.tv.run(staged, "--update", **env))
        self.assertEqual(self.tv.current, "1.1.0")

    def test_nobody_is_logged_in(self) -> None:
        """The suite says so: nothing can answer, and nothing is wrong."""
        self.tv.suite()
        env = {"BIGSCREEN_SERVICE_BACKEND": "xdg-supervisor"}
        self.ok(self.tv.run(self.tv.release("1.0.0"), **env))
        said = self.ok(self.update("1.1.0", STUB_SUITE_ACTIVE="waiting", STUB_STATE="down", **env))
        self.assertIn("is installed; it starts at the next login.", said)
        self.assertEqual((self.tv.current, self.reported()), ("1.1.0", "; it starts at the next login\n"))
        # It runs, so it has to answer.
        self.ok(self.update("1.2.0", STUB_STATE="down", **env), 1)
        self.assertEqual((self.tv.current, self.reported()), ("1.1.0", ""))

    def test_a_suite_that_does_not_say_is_not_good_news(self) -> None:
        loaded = 'echo \'{"load": "loaded", "active": "waiting"}\''
        unknown = 'echo \'{"load": "not-found"}\''
        cases = {
            "gone": ("suite", ""), "gone, older record": ("", ""), "forgot the service": ("suite", f"{unknown}; exit 4"),
            "garbled": ("suite", "echo waiting"), "garbled, by nobody": ("none", "echo not-found; exit 4"),
            "failed": ("suite", f"{loaded}; exit 1"), "failed, by nobody": ("none", f"{unknown}; exit 1"),
            "hangs": ("suite", f"{loaded}; exec sleep 30"), "hangs, by nobody": ("none", f"{unknown}; exec sleep 30"),
        }
        for name, (backend, says) in cases.items():
            with self.subTest(name):
                tv = self.tv = Television(systemd=False)
                self.addCleanup(tv.close)
                self.ok(tv.run(tv.release("1.0.0"), BIGSCREEN_SERVICE_BACKEND=backend or "xdg-supervisor"))
                record = {**self.described(), "backend": backend} if backend else {}
                write(tv.data / "services.json", json.dumps(record))
                if says:
                    write(tv.home / ".local/bin/bigscreen-suite", SAYS.format(says), 0o755)
                said = self.ok(self.update("1.1.0", STUB_STATE="down", PLASMA_GLANCE_SUITE_SECONDS="1"), 1)
                self.assertIn("going back to 1.0.0", said)
                self.assertEqual((tv.current, self.reported()), ("1.0.0", ""))
                self.assertEqual((tv.data / "failed-version").read_text(), "1.1.0\n")

    def test_its_uninstaller_leaves_the_services_to_the_suite(self) -> None:
        self.tv.suite()
        env = {"BIGSCREEN_SERVICE_BACKEND": "xdg-supervisor"}
        installer = self.tv.release("1.0.0")
        self.ok(self.tv.run(installer, **env))
        self.ok(self.tv.run(installer, "--uninstall", **env))
        self.assertFalse(self.tv.data.exists())
        self.assertEqual((asked(self.tv), self.tv.logged("systemctl")), ([], []))

    def test_systemd_by_name_is_as_always(self) -> None:
        self.ok(self.tv.run(self.tv.release("1.0.0"), BIGSCREEN_SERVICE_BACKEND="systemd-user"))
        self.assertTrue((self.tv.units / SERVICE).exists())
        self.assertFalse((self.tv.data / "services.json").exists())

    def test_none(self) -> None:
        said = self.ok(self.tv.run(self.tv.release("1.0.0"), BIGSCREEN_SERVICE_BACKEND="none"))
        self.assertTrue((self.tv.data / "services.json").exists())
        self.assertNotIn("WITHOUT", said, "the suite says it itself")


class ByItself(Case):
    """Nobody says what runs the services: it is looked for."""

    def test_with_the_suite_it_uses_its_services(self) -> None:
        self.tv.suite()
        self.ok(self.tv.run(self.tv.release("1.0.0")))
        self.no_units()
        self.assertEqual(asked(self.tv), [f"enable {SERVICE}", f"restart {SERVICE}", f"enable {TIMER}"])
        self.ok(self.tv.run(self.tv.release("1.1.0"), "--no-auto-update"))
        self.assertEqual(asked(self.tv), [f"enable {SERVICE}", f"restart {SERVICE}", f"disable {TIMER}"])
        self.assertEqual(self.tv.current, "1.1.0")

    def test_services_that_do_not_start_are_a_failure(self) -> None:
        self.tv.suite()
        said = self.ok(self.tv.run(self.tv.release("1.0.0"), STUB_SUITE_FAIL="enable"), 1)
        self.assertIn("did not come up. See: ", said)
        self.assertEqual(asked(self.tv), [f"enable {SERVICE}", f"disable {SERVICE}"])
        said = self.ok(self.tv.run(self.tv.release("1.0.0"), STUB_SUITE_FAIL="disable"), 0)
        said = self.ok(self.tv.run(self.tv.release("1.0.0"), "--no-auto-update", STUB_SUITE_FAIL="disable"), 1)
        self.assertIn("its nightly update could not be turned on or off", said)
        # The same command again starts them.
        self.ok(self.tv.run(self.tv.release("1.0.0")))

    def test_without_anything_it_installs_and_says_so(self) -> None:
        said = self.ok(self.tv.run(self.tv.release("1.0.0")))
        self.no_units()
        self.assertEqual(self.tv.current, "1.0.0")
        self.assertTrue((self.tv.data / "services.json").exists())
        for words in ("WITHOUT its services", "install the suite", "plasma-bigscreen-suite/releases/latest",
                      "/current/bin/plasma-glance-service", "plasma-glance update"):
            self.assertIn(words, said)
        # An update changes the release all the same; the one that runs is not asked to be it.
        self.assertIn("Nothing here restarts", self.ok(self.update("1.1.0", STUB_STATE="down")))
        self.assertEqual((self.tv.current, self.reported()), ("1.1.0", "; it runs when Glance is started again\n"))
        self.assertEqual(self.described()["backend"], "none")
        # The suite, installed later, does not know the service before an installation told it.
        self.tv.suite()
        self.assertIn("Nothing here restarts", self.ok(self.update("1.2.0", STUB_STATE="down")))
        installer = self.tv.data / "current/share/plasma-glance/install.sh"
        self.assertNotIn("WITHOUT", self.ok(self.tv.run(self.tv.release("1.2.0"))))
        self.assertIn(f"enable {SERVICE}", asked(self.tv))
        self.ok(self.tv.run(installer, "--uninstall"))
        self.assertEqual(asked(self.tv), [f"disable {TIMER}", f"disable {SERVICE}"])
        self.assertFalse(self.tv.data.exists())

    def test_a_suite_that_cannot_help(self) -> None:
        self.tv.suite()
        for env in ({"STUB_SUITE_OLD": "1"}, {"STUB_SUITE_BACKEND": "none"}, {"STUB_SUITE_BACKEND": "systemd-user"}):
            self.assertIn("WITHOUT", self.ok(self.tv.run(self.tv.release("1.0.0"), **env)))
            self.assertEqual(asked(self.tv), [])

    def test_no_start_starts_nothing(self) -> None:
        self.tv.suite()
        self.assertIn("nothing was started", self.ok(self.tv.run(self.tv.release("1.0.0"), "--no-start")))
        self.assertEqual(asked(self.tv), [])
        self.no_units()

    def test_how_the_suite_lays_out_its_answer_does_not_matter(self) -> None:
        self.tv.suite()
        command = self.tv.home / ".local/bin/bigscreen-suite"
        write(command, command.read_text().replace('"backend": "%s"', '"backend":\\n  "%s"'), 0o755)
        self.assertIn("WITHOUT", self.ok(self.tv.run(self.tv.release("1.0.0"), STUB_SUITE_BACKEND="none")))
        self.assertNotIn("WITHOUT", self.ok(self.tv.run(self.tv.release("1.0.0"))))

    def test_the_suite_is_looked_for_in_one_place(self) -> None:
        # Where the suite puts it, and where the programs look: not whatever PATH has.
        write(self.tv.path / "bigscreen-suite", SUITE, 0o755)
        self.assertIn("WITHOUT", self.ok(self.tv.run(self.tv.release("1.0.0"))))
        self.assertEqual(self.tv.logged("bigscreen-suite"), [])

    def test_uninstall_keeps_the_files_when_a_service_does_not_stop(self) -> None:
        self.tv.suite()
        installer = self.tv.release("1.0.0")
        self.ok(self.tv.run(installer))
        said = self.ok(self.tv.run(installer, "--uninstall", STUB_SUITE_FAIL="disable"), 1)
        self.assertIn(f"could not stop {TIMER}", said)
        self.assertTrue(self.tv.data.exists())

    def test_units_without_systemctl_change_nothing(self) -> None:
        """A home that came from another system, or a container that shares it."""
        write(self.tv.units / SERVICE, "[Unit]\n")
        before = self.tv.installed()
        said = self.ok(self.tv.run(self.tv.release("1.0.0")), 1)
        self.assertIn("Nothing was changed", said)
        self.assertIn("BIGSCREEN_SUITE_SERVICE_BACKEND=auto bigscreen-suite install", said)
        self.assertEqual(self.tv.installed(), before)

    def test_a_home_with_unusual_letters(self) -> None:
        home = self.tv.root / 'a "b" & c\\d|e'
        home.mkdir()
        self.ok(self.tv.run(self.tv.release("1.0.0"), XDG_DATA_HOME=str(home), BIGSCREEN_SERVICE_BACKEND="none"))
        described = json.loads((home / "plasma-glance/services.json").read_text())
        self.assertEqual(
            described["services"][1]["program"][0], str(home / "plasma-glance/current/bin/plasma-glance")
        )


class Systemd(Case):
    systemd = True

    def test_back_on_systemd_the_description_goes(self) -> None:
        # The suite moved the services to systemd: it forgot them and runs the installer again.
        self.tv.suite()
        self.ok(self.tv.run(self.tv.release("1.0.0"), BIGSCREEN_SERVICE_BACKEND="xdg-supervisor"))
        self.ok(self.tv.run(self.tv.release("1.0.0")))
        self.assertTrue((self.tv.units / SERVICE).exists())
        self.assertFalse((self.tv.data / "services.json").exists())
        self.assertEqual(asked(self.tv), [])

    def test_what_the_suite_runs_stays_with_it(self) -> None:
        self.tv.suite()
        self.ok(self.tv.run(self.tv.release("1.0.0"), BIGSCREEN_SERVICE_BACKEND="xdg-supervisor"))
        write(self.tv.home / f"suite/{SERVICE}", "")  # the suite took it over
        self.ok(self.tv.run(self.tv.release("1.1.0")))
        self.no_units()
        self.assertEqual(asked(self.tv)[0], f"enable {SERVICE}")

    def test_a_manager_that_does_not_answer(self) -> None:
        (self.tv.path / "systemctl").unlink()
        write(self.tv.path / "systemctl", "#!/bin/sh\nexit 1\n", 0o755)
        said = self.ok(self.tv.run(self.tv.release("1.0.0")))
        self.assertIn("When this system does use systemd, run this again", said)


class SwitchedOff(Case):
    """Only an installation from nothing turns the nightly update on. Who switched it off keeps it off."""

    systemd = True
    TURNED_ON = "systemctl --user enable --now plasma-glance-update.timer"

    def switched_off(self) -> None:
        self.ok(self.tv.run(self.tv.release("1.0.0")))
        self.assertEqual(self.tv.logged(self.TURNED_ON), [self.TURNED_ON])
        # As Glance Settings or a person does it.
        self.tv.run(write(self.tv.root / "off.sh", "systemctl --user disable --now plasma-glance-update.timer\n"))

    def test_an_update_leaves_it_off(self) -> None:
        self.switched_off()
        self.ok(self.update("1.1.0"))
        self.assertEqual(self.tv.logged(self.TURNED_ON), [])
        self.ok(self.update("1.2.0", STUB_STATE="down"), 1)
        self.assertEqual((self.tv.current, self.tv.logged(self.TURNED_ON)), ("1.1.0", []))
        self.ok(self.tv.run(self.staged("1.3.0"), "--update"))
        self.assertEqual((self.tv.current, self.tv.logged(self.TURNED_ON)), ("1.3.0", []))

    def test_the_suite_and_a_second_installation_leave_it_off(self) -> None:
        self.switched_off()
        said = self.ok(self.tv.run(self.tv.release("1.1.0"), BIGSCREEN_SERVICE_BACKEND="systemd-user"))
        self.assertEqual(self.tv.logged(self.TURNED_ON), [])
        self.assertIn("nightly update is switched off and stays off", said)
        self.assertIn("systemctl --user enable --now plasma-glance-update.timer", said)
        self.ok(self.tv.run(self.tv.release("1.2.0")))
        self.assertEqual(self.tv.logged(self.TURNED_ON), [])

    def test_one_that_is_on_stays_on(self) -> None:
        self.ok(self.tv.run(self.tv.release("1.0.0")))
        self.ok(self.update("1.1.0"))
        self.assertEqual(self.tv.logged(self.TURNED_ON), [self.TURNED_ON])

    def test_after_no_start_nobody_switched_it_off(self) -> None:
        self.ok(self.tv.run(self.tv.release("1.0.0"), "--no-start"))
        self.ok(self.tv.run(self.tv.release("1.0.0")))
        self.assertEqual(self.tv.logged(self.TURNED_ON), [self.TURNED_ON])

    def test_without_systemd(self) -> None:
        (self.tv.path / "systemctl").unlink()
        self.tv.suite()
        self.ok(self.tv.run(self.tv.release("1.0.0"), "--no-auto-update"))
        self.assertIn("disable plasma-glance-update.timer", asked(self.tv))
        said = self.ok(self.tv.run(self.tv.release("1.1.0")))
        self.assertNotIn("enable plasma-glance-update.timer", asked(self.tv))
        self.assertIn("nightly update is switched off and stays off", said)


class FailedBuilds(Case):
    """A release that cannot be built is not built again every night."""

    systemd = True

    def setUp(self) -> None:
        super().setUp()
        self.ok(self.tv.run(self.tv.release("1.0.0")))
        self.tv.runtime(qt="6.9.0")  # the released programs do not fit: every release is built

    def updater(self, *program: str) -> dict[str, str]:
        """The environment systemd gives the process 4711, which runs `program`."""
        write(self.tv.root / "proc/4711/cmdline", "\0".join(program) + "\0")
        return {"SYSTEMD_EXEC_PID": "4711"}

    def nightly(self) -> dict[str, str]:
        return self.updater(f"{self.tv.data}/current/bin/plasma-glance", "update")

    def built(self) -> bool:
        return bool(self.tv.logged("cmake -S"))

    def held(self) -> str:
        path = self.tv.data / "build-failed"
        return path.read_text() if path.exists() else ""

    def test_one_attempt_by_night(self) -> None:
        for step, why in (("configure", "the build could not be configured"), ("build", "the build failed"),
                          ("install", "the build could not be installed")):
            with self.subTest(step):
                (self.tv.data / "build-failed").unlink(missing_ok=True)
                self.ok(self.update("1.1.0", STUB_CMAKE_FAIL=step, **self.nightly()), 1)
                self.assertTrue(self.built())
                first = self.reported()
                self.assertIn(why, first)
                self.assertIn("It is built again only for Update now, plasma-glance update or a newer release.", first)
                self.assertEqual(self.held(), "1.1.0\n" + first)
                said = self.ok(self.update("1.1.0", **self.nightly()), 1)
                self.assertFalse(self.built(), "not again, though it would work now")
                self.assertEqual(self.reported(), first, "the record keeps its reason")
                self.assertIn("is not built again", said)
                self.assertEqual(self.tv.current, "1.0.0")

    def test_a_person_and_a_newer_release_try_again(self) -> None:
        terminal = self.updater("/usr/bin/plasmashell")  # what it was started from has systemd's variable
        people = ({}, {"SYSTEMD_EXEC_PID": "4712"}, {"SYSTEMD_EXEC_PID": "../x"}, terminal)
        for version, extra in (*(("1.1.0", person) for person in people), ("1.2.0", None)):
            with self.subTest(version=version, extra=extra):
                write(self.tv.data / "build-failed", "1.1.0\nwhy\n")
                extra = self.nightly() if extra is None else extra
                self.ok(self.update(version, STUB_CMAKE_FAIL="build", **extra), 1)
                self.assertTrue(self.built())
                self.assertEqual(self.held().split("\n")[0], version)

    def test_the_suites_nightly_job_says_so_itself(self) -> None:
        self.ok(self.update("1.1.0", STUB_CMAKE_FAIL="build"), 1)
        self.ok(self.update("1.1.0", PLASMA_GLANCE_NIGHTLY="1"), 1)
        self.assertFalse(self.built())
        job = json.loads((PACKAGING / "services.json.in").read_text())["services"][1]
        self.assertEqual(job["environment"], {"PLASMA_GLANCE_NIGHTLY": "1"})

    def test_a_first_installation_that_fails_leaves_nothing(self) -> None:
        fresh = Television()
        self.addCleanup(fresh.close)
        fresh.runtime(qt="6.9.0")
        done = fresh.run(fresh.release("1.0.0"), "--source-tarball", str(fresh.source("1.0.0")), STUB_CMAKE_FAIL="build")
        self.assertEqual(done.returncode, 1)
        self.assertNotIn("built again", done.stderr, "nothing here updates at night")
        self.assertEqual([path for path in fresh.home.rglob("*") if not path.is_dir()], [])

    def test_a_success_forgets_it(self) -> None:
        self.ok(self.update("1.1.0", STUB_CMAKE_FAIL="build"), 1)
        self.ok(self.update("1.1.0"))
        self.assertEqual((self.tv.current, self.held()), ("1.1.0", ""))

    def test_released_programs_that_fit_by_now_are_used(self) -> None:
        self.ok(self.update("1.1.0", STUB_CMAKE_FAIL="build"), 1)
        self.tv.runtime()
        self.ok(self.update("1.1.0", **self.nightly()))
        self.assertEqual((self.tv.current, self.held(), self.built()), ("1.1.0", "", False))

    def test_missing_tools_are_no_failed_build(self) -> None:
        # They are installed, and the next night builds.
        cmake = self.tv.path / "cmake"
        stub = cmake.resolve()
        cmake.unlink()
        self.ok(self.update("1.1.0", **self.nightly()), 1)
        self.assertEqual(self.held(), "")
        cmake.symlink_to(stub)
        self.ok(self.update("1.1.0", **self.nightly()))
        self.assertEqual(self.tv.current, "1.1.0")

    def interrupted(self, number: int) -> str:
        """A build that ends with this signal to all of the installer, as systemd stops a unit."""
        (self.tv.path / "cmake").unlink(missing_ok=True)
        write(self.tv.path / "cmake", f'#!/bin/sh\ncp "{self.tv.data}/build-failed" "{self.tv.root}/during"\n'
              f"kill -{number} $PPID\nexit 1\n", 0o755)
        done = self.update("1.1.0", **self.nightly())
        self.assertNotEqual(done.returncode, 0)
        return self.held()

    def test_switched_off_in_the_middle_is_no_failure(self) -> None:
        self.assertEqual(self.interrupted(15), "")
        self.assertIn("did not finish", (self.tv.root / "during").read_text())
        # Ended by systemd after the updater gave up on it.
        clock = self.tv.root / "clock"
        (self.tv.path / "date").unlink()
        write(self.tv.path / "date", f'#!/bin/sh\necho x >>"{clock}"\nexpr $(wc -l <"{clock}") \\* 1600\n', 0o755)
        for tool in ("expr", "wc"):
            (self.tv.path / tool).symlink_to(shutil.which(tool))
        self.assertIn("did not finish", self.interrupted(15))
        # Killed, as the updater does when it takes too long: not every night again.
        self.assertIn("did not finish", self.interrupted(9))

    def test_it_leaves_the_computer_to_the_person(self) -> None:
        real = shutil.which("nice")
        (self.tv.path / "nice").unlink()
        write(self.tv.path / "nice", f'#!/bin/sh\necho "nice $*" >>"$STUB_LOG"\nexec {real} "$@"\n', 0o755)
        (self.tv.path / "nproc").unlink(missing_ok=True)
        for cores, jobs in ((1, 1), (2, 1), (4, 2), (6, 3), (32, 4)):
            with self.subTest(cores):
                write(self.tv.path / "nproc", f"#!/bin/sh\necho {cores}\n", 0o755)
                self.ok(self.update(f"1.1.{cores}"))
                build, = self.tv.logged("nice -n 19 cmake --build")
                self.assertTrue(build.endswith(f" -j{jobs}"), build)
        # An installation that somebody waits for uses all of it.
        self.ok(self.tv.run(self.tv.release("1.2.0"), "--source-tarball", str(self.tv.source("1.2.0"))))
        self.assertEqual(self.tv.logged("nice"), [])
        self.assertTrue(self.tv.logged("cmake --build")[0].endswith(" -j32"))


class Programs(Case):
    """A prebuilt program is started only after its file was found to fit."""

    systemd = True

    def test_one_that_does_not_fit_is_never_run(self) -> None:
        installer = self.tv.release("1.0.0", program=elf(ARM64, interpreter=GLIBC))
        done = self.tv.run(installer)
        said = self.ok(done, 1)
        self.assertIn("Not using the prebuilt binaries: they do not fit this system: plasma-glance: ", said)
        self.assertIn("there is no source to build it from", said)
        self.assertEqual(self.tv.logged("service"), [], "nothing of the release was started")
        self.ok(self.tv.run(installer, "--source-tarball", str(self.tv.source("1.0.0"))))
        self.assertTrue(self.tv.logged("cmake --install"))
        self.assertEqual(self.tv.current, "1.0.0")
        # Started once, after the build: not before it.
        lines = self.tv.logged()
        self.assertEqual(len(self.tv.logged("service 1.0.0 --self-check")), 1)
        built = next(i for i, line in enumerate(lines) if line.startswith("cmake --install"))
        self.assertGreater(lines.index("service 1.0.0 --self-check"), built)
        # The release says itself that it was built here, and why: the updater writes it down.
        why = (self.tv.data / "current/share/plasma-glance/BUILT_HERE").read_text()
        self.assertRegex(why, r"^they do not fit this system: plasma-glance: .*\n$")
        self.ok(self.tv.run(self.tv.release("1.1.0")))
        self.assertFalse((self.tv.data / "current/share/plasma-glance/BUILT_HERE").exists())

    def test_qts_private_symbols_under_another_name(self) -> None:
        """Fedora 45: everything else fits, and the loader would refuse to start it."""
        machine = {"x86_64": 62, "aarch64": 183}.get(os.uname().machine)
        if sys.platform != "linux" or machine is None:
            self.skipTest("compared with the programs of this system, which have to be Linux's")
        loader = subprocess.run(["readelf", "-p", ".interp", shutil.which("sh")], capture_output=True, text=True)
        interpreter = re.search(r"(/\S+)", loader.stdout.split("]")[-1])[1]
        write(self.tv.root / "libraries/libQt6Qml.so.6",
              elf(machine, defines=("Qt_6", "Qt_6.12", "Qt_6.12_PRIVATE_API")))
        program = elf(machine, interpreter=interpreter, requires={"libQt6Qml.so.6": ["Qt_6", "Qt_6_PRIVATE_API"]})
        installer = self.tv.release("1.0.0", program=program)
        said = self.ok(self.tv.run(installer, "--source-tarball", str(self.tv.source("1.0.0"))))
        self.assertIn("they do not fit this system: plasma-glance: libQt6Qml.so.6 has no Qt_6_PRIVATE_API.", said)
        self.assertEqual(len(self.tv.logged("service 1.0.0")), 1, "only what was built was started")

    def test_a_staged_release_that_no_longer_fits(self) -> None:
        """The system was upgraded while it waited. It is not started, and not called bad for ever."""
        self.ok(self.tv.run(self.tv.release("1.0.0")))
        staged = self.staged("1.1.0")
        write(self.tv.data / "releases/1.1.0/bin/plasma-glance", elf(ARM64, interpreter=GLIBC), 0o755)
        report = self.tv.root / "report"
        said = self.ok(self.tv.run(staged, "--update", PLASMA_GLANCE_REPORT=str(report)), 1)
        self.assertIn("the staged Plasma Glance 1.1.0 cannot be used: they do not fit this system", said)
        self.assertIn("they do not fit this system", report.read_text())
        self.assertEqual((self.tv.current, self.tv.logged("service")), ("1.0.0", []))
        self.assertFalse((self.tv.data / "failed-version").exists())
        self.assertFalse((self.tv.data / "releases/1.1.0").exists(), "the next run downloads it again")

    def test_a_symbol_that_is_missing_is_found_before_the_switch(self) -> None:
        """Versions say nothing about single symbols: the self-check looks all of them up at once."""
        installer = self.tv.release("1.0.0")
        service = installer.parents[2] / "bin/plasma-glance-service"
        write(service, 'echo "service $* ${LD_BIND_NOW:-}" >>"$STUB_LOG"\n'.join(("#!/bin/sh\n", "")), 0o755)
        self.ok(self.tv.run(installer))
        self.assertEqual(self.tv.logged("service"), ["service --self-check 1"])
        staged = self.staged("1.1.0")
        shutil.copy(service, self.tv.data / "releases/1.1.0/bin/plasma-glance-service")
        self.ok(self.tv.run(staged, "--update"))
        self.assertEqual(self.tv.logged("service"), ["service --self-check 1"])

    def test_a_check_that_cannot_be_made_starts_nothing(self) -> None:
        installer = self.tv.release("1.0.0")
        (self.tv.path / "od").unlink()
        self.assertIn("cannot be checked without awk and od", self.ok(self.tv.run(installer), 1))
        self.assertEqual(self.tv.logged("service"), [])
        (self.tv.path / "od").symlink_to(shutil.which("od"))
        (installer.parent / "fits.awk").unlink()
        self.assertIn("they do not fit this system", self.ok(self.tv.run(installer), 1))
        self.assertEqual(self.tv.logged("service"), [])

    def test_qt_without_its_tools(self) -> None:
        # No qtpaths6 or qmake6: the version its library defines. Needs a compiled `sh` to compare.
        machine = {"x86_64": 62, "aarch64": 183}.get(os.uname().machine)
        if sys.platform != "linux" or machine is None:
            self.skipTest("the libraries of this test are Linux's")
        self.tv.runtime(qt="")
        library = self.tv.root / "libraries/libQt6Core.so.6"
        said = self.ok(self.tv.run(self.tv.release("1.0.0")), 1)
        self.assertIn("they need Qt 6.12.0, this has none", said)
        write(library, elf(machine, defines=("Qt_6", "Qt_6.7")))
        said = self.ok(self.tv.run(self.tv.release("1.0.0")), 1)
        self.assertIn("this has 6.7", said)
        write(library, elf(machine, defines=("Qt_6", "Qt_6.9", "Qt_6.12")))
        self.ok(self.tv.run(self.tv.release("1.0.0")))

    def test_who_is_asked_for_qts_version(self) -> None:
        self.tv.runtime(qt="")
        for tool, answer in (("qmake6", "6.5.1"), ("qtpaths6", "6.5.2")):
            write(self.tv.path / tool, f"#!/bin/sh\necho {answer}\n", 0o755)
            self.assertIn(f"this has {answer}", self.ok(self.tv.run(self.tv.release("1.0.0")), 1))
        # The loader's cache knows best. Where there is none, musl's ldconfig is not run: it writes links.
        self.tv.runtime(qt="6.5.3")
        self.assertIn("this has 6.5.3", self.ok(self.tv.run(self.tv.release("1.0.0")), 1))
        (self.tv.root / "etc/ld.so.cache").unlink()
        self.assertIn("this has 6.5.2", self.ok(self.tv.run(self.tv.release("1.0.0")), 1))
        self.assertEqual(self.tv.logged("ldconfig"), [])

    def test_layershellqt_too_old(self) -> None:
        self.tv.runtime(layer_shell="6.5.0")
        said = self.ok(self.tv.run(self.tv.release("1.0.0")), 1)
        self.assertIn("they need LayerShellQt 6.8.4, this has 6.5.0", said)
        self.assertEqual(self.tv.logged("service"), [])


class BuildTools(Case):
    """What is missing is named in the words of the package manager that is here."""

    systemd = True
    NAMES = {
        "zypper": ("sudo zypper install", "rpm-suse"),
        "dnf": ("sudo dnf install", "rpm-fedora"),
        "apk": ("sudo apk add", "apk"),
        "apt-get": ("sudo apt install", "deb"),
        "pacman": ("sudo pacman -S --needed", "pacman"),
        "xbps-install": ("sudo xbps-install -S", "xbps"),
        "emerge": ("sudo emerge --ask", "portage"),
        "nix": ("nix profile install", "nix"),
        "nixos-rebuild": ("then run nixos-rebuild switch:", "nix"),
        "transactional-update": ("sudo transactional-update pkg install", "rpm-suse"),
    }

    def packages(self) -> dict[str, dict]:
        import tomllib

        raw = tomllib.loads((PACKAGING / "capabilities.toml").read_text())
        self.assertEqual(raw["schema"], 1)
        return raw["capabilities"]

    def without_cmake(self) -> str:
        (self.tv.path / "cmake").unlink(missing_ok=True)
        installer = self.tv.release("1.0.0")
        done = self.tv.run(installer, "--source-tarball", str(self.tv.source("1.0.0")), "--from-source")
        said = self.ok(done, 1)
        self.assertIn("cmake and a C++ compiler are needed to build it", said)
        self.assertIn("Nothing that was installed before has been changed.", said)
        # The same for the updater, in one line.
        report = self.tv.root / "report"
        self.ok(self.tv.run(installer, "--source-tarball", str(self.tv.source("1.0.0")),
                            "--from-source", PLASMA_GLANCE_REPORT=str(report)), 1)
        line = report.read_text()
        self.assertTrue(line.startswith("the released programs cannot be used (a build from source was asked for), and "
                                        "cmake and a C++ compiler are needed to build it. Install the tools once: "), line)
        self.assertEqual(line.count("\n"), 1)
        named = said.split("install the tools once:\n")[1].split("Nothing that was")[0]
        self.assertEqual(line.split("tools once: ")[1].split(), named.split())
        return said

    def test_every_family_has_every_name(self) -> None:
        packages = self.packages()
        self.assertEqual(tuple(packages), NEEDED)
        for name, entry in packages.items():
            self.assertEqual(tuple(entry["packages"]), FAMILIES, name)
            self.assertTrue(entry["title"] and entry["source"].startswith("https://"), name)

    def test_each_package_manager(self) -> None:
        for tool, (command, family) in self.NAMES.items():
            with self.subTest(tool):
                write(self.tv.path / tool, "#!/bin/sh\nexit 1\n", 0o755)
                prefix = "nixpkgs#" if tool == "nix" else ""
                names = " ".join(prefix + entry["packages"][family] for entry in self.packages().values())
                self.assertIn(f"{command} {names}\n", self.without_cmake())
                (self.tv.path / tool).unlink()

    def test_the_televisions_line(self) -> None:
        write(self.tv.path / "apt", "#!/bin/sh\nexit 1\n", 0o755)
        self.assertIn(
            "  sudo apt install cmake g++ make qt6-base-dev qt6-declarative-dev qt6-multimedia-dev qt6-wayland-dev "
            "liblayershellqtinterface-dev\n",
            self.without_cmake(),
        )

    def test_a_system_made_from_an_image(self) -> None:
        write(self.tv.root / "run/ostree-booted", "")
        write(self.tv.path / "dnf", "#!/bin/sh\nexit 1\n", 0o755)
        self.tv.env["GLANCE_ROOT"] = str(self.tv.root)
        self.assertIn("add these packages to your image definition", self.without_cmake())
        write(self.tv.path / "rpm-ostree", "#!/bin/sh\nexit 1\n", 0o755)
        said = self.without_cmake()
        self.assertIn("sudo rpm-ostree install cmake gcc-c++", said)
        self.assertIn("then restart the computer", said)

    def test_no_package_manager_anybody_knows(self) -> None:
        said = self.without_cmake()
        self.assertIn("install these with your system's package manager, or build them from source:", said)
        for entry in self.packages().values():
            self.assertIn(entry["title"] + ":", said)
            self.assertIn(entry["source"], said)

    def test_doas_and_neither(self) -> None:
        write(self.tv.path / "apk", "#!/bin/sh\nexit 1\n", 0o755)
        (self.tv.path / "sudo").unlink()
        self.assertIn("  as root: apk add cmake", self.without_cmake())
        write(self.tv.path / "doas", "#!/bin/sh\nexit 1\n", 0o755)
        self.assertIn("  doas apk add cmake", self.without_cmake())

    def test_ninja_does_for_make(self) -> None:
        (self.tv.path / "make").unlink()
        installer = self.tv.release("1.0.0")
        arguments = (installer, "--source-tarball", str(self.tv.source("1.0.0")))
        self.assertIn("make or ninja is needed", self.ok(self.tv.run(*arguments, "--from-source"), 1))
        write(self.tv.path / "ninja", "#!/bin/sh\nexit 1\n", 0o755)
        self.ok(self.tv.run(*arguments, "--from-source"))
        self.assertTrue(self.tv.logged("cmake -G Ninja -S "))


class Checksums(Case):
    """Every download is compared with SHA256SUMS, with whatever program there is for it."""

    systemd = True

    def test_every_program_for_it(self) -> None:
        self.tv.publish("1.0.0")
        for names in (("sha256sum",), ("shasum",)):
            with self.subTest(names):
                self.tv.sums(*names, busybox=True)
                self.ok(self.tv.get())
                self.assertEqual(len(self.tv.logged(names[0])), 2, "the programs and the source")
                shutil.rmtree(self.tv.data)

    def test_a_wrong_file_is_found_by_every_program(self) -> None:
        folder = self.tv.publish("1.0.0")
        with (folder / "plasma-glance-1.0.0-x86_64.tar.gz").open("ab") as file:
            file.write(b"x")
        for names in (("sha256sum",), ("shasum",)):
            with self.subTest(names):
                self.tv.sums(*names, busybox=True)
                self.assertIn("do not match SHA256SUMS", self.ok(self.tv.get(), 1))
                self.assertFalse(self.tv.data.exists())

    def test_the_check_is_never_left_out(self) -> None:
        folder = self.tv.publish("1.0.0")
        # A program that says nothing, or fails.
        for body in ("exit 0", "exit 1", "echo short"):
            write(self.tv.path / "sha256sum", f"#!/bin/sh\n{body}\n", 0o755)
            self.assertIn("do not match SHA256SUMS", self.ok(self.tv.get(), 1))
        self.tv.sums()
        self.assertIn("get.sh needs sha256sum or shasum", self.ok(self.tv.get(), 1))
        self.assertEqual(self.tv.logged("curl"), [])
        # A name that only looks like the one in the list.
        self.tv.sums("sha256sum")
        listed = (folder / "SHA256SUMS").read_text()
        write(folder / "SHA256SUMS", listed.replace("plasma-glance-1.0.0-x86", "xplasma-glance-1.0.0-x86"))
        self.assertIn("is not listed in SHA256SUMS", self.ok(self.tv.get(), 1))
        write(folder / "SHA256SUMS", listed.replace("plasma-glance-1.0.0-x86", "plasma-glance-1x0.0-x86"))
        self.assertIn("is not listed in SHA256SUMS", self.ok(self.tv.get(), 1))
        self.assertFalse(self.tv.data.exists())
        # The form of a checksum for a binary file, and no newline at the end.
        write(folder / "SHA256SUMS", listed.replace("  plasma", " *plasma").rstrip("\n"))
        self.ok(self.tv.get())


class TheSuitesArchive(Case):
    """BIGSCREEN_ARTIFACT: the archive the suite chose, downloaded and checked."""

    systemd = True

    def test_it_is_used_instead_of_a_download(self) -> None:
        folder = self.tv.publish("1.0.0")
        archive = shutil.copy(folder / "plasma-glance-1.0.0-x86_64.tar.gz", self.tv.root / "tmp")
        self.ok(self.tv.get(BIGSCREEN_ARTIFACT=str(archive), STUB_ARCH="x86_64"))
        self.assertEqual(self.tv.current, "1.0.0")
        self.assertEqual([line for line in self.tv.logged("curl") if "x86_64.tar.gz" in line], [])

    def test_it_is_checked_again(self) -> None:
        self.tv.publish("1.0.0")
        archive = write(self.tv.root / "tmp/plasma-glance-1.0.0-x86_64.tar.gz", "something else")
        self.assertIn("do not match SHA256SUMS", self.ok(self.tv.get(BIGSCREEN_ARTIFACT=str(archive)), 1))
        other = write(self.tv.root / "tmp/plasma-glance-0.9.0-x86_64.tar.gz", "another release's")
        self.assertIn("is not listed", self.ok(self.tv.get(BIGSCREEN_ARTIFACT=str(other)), 1))
        self.assertFalse(self.tv.data.exists())

    def test_one_that_does_not_start_is_built_from_the_source(self) -> None:
        folder = self.tv.publish("1.0.0", check="1")
        archive = shutil.copy(folder / "plasma-glance-1.0.0-x86_64.tar.gz", self.tv.root / "tmp")
        self.assertIn("they do not start here", self.ok(self.tv.get(BIGSCREEN_ARTIFACT=str(archive))))
        self.assertTrue(self.tv.logged("cmake --install"))


class Everywhere(unittest.TestCase):
    def test_every_code_is_one_of_the_suites(self) -> None:
        """Programs match on them, so none may be made up (the suite's docs/contracts.md, section 16)."""
        known = {"kde.bigscreen-missing", "kde.kwin-missing", "kde.layershellqt-missing", "qt.too-old",
                 "qt.no-multimedia", "qt.no-wayland-client", "binary.no-program", "dbus.no-session-bus",
                 "service.no-user-manager", "media.no-vaapi"}
        needs = json.loads((PACKAGING / "requirements.json").read_text())
        entries = needs["requires"] + [entry for feature in needs["features"] for entry in feature["requires"]]
        self.assertEqual({entry["code"] for entry in entries} - known, set())

    def test_no_script_knows_a_distribution_by_name(self) -> None:
        for name in ("get.sh", "install.sh", "fits.awk"):
            text = (PACKAGING / name).read_text()
            self.assertNotIn("os-release", text)
            for word in ("neon", "ubuntu", "debian_version", "fedora-release", "alpine-release", "lsb_release"):
                self.assertNotIn(word, text.lower(), name)

    def test_the_stubs_cover_what_the_scripts_call(self) -> None:
        self.assertNotIn("python3", TOOLS, "the installer needs no Python")
        self.assertTrue((SOURCE / "tests/fixtures/stubs/make").exists())


if __name__ == "__main__":
    unittest.main()
