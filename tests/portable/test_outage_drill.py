"""neon-outage.yml repeats the jobs a pull request waits for: they must stay those of ci.yml, but
for what the drill changes."""

from __future__ import annotations

import re
import unittest
from pathlib import Path

WORKFLOWS = Path(__file__).resolve().parents[2] / ".github" / "workflows"
# The jobs a pull request waits for, by their id in ci.yml and in the drill. Not the release jobs:
# the drill may not hold their rights.
REPORT, DRILL_REPORT = "report", "drill-report"
TESTS = ("ci", "package", "package-fedora", "fedora", "ubuntu", "ubuntu-stock", "alpine",
         "unknown-distribution")
JOBS = {**{name: name for name in TESTS}, REPORT: DRILL_REPORT}
# The drill hides hosts, uses no cache, and is not started with ci.yml's own drills.
DIFFERENT = ("blackhole-hosts", "compiler-cache", "cache-key-commands")
# ci.yml's `package` may run in a prepared image, which its job `images` chooses. The drill has no
# such job: it runs in the plain image, where everything is downloaded, which is what it is for.
IMAGES = "images"
PREPARED = "      image: ${{ needs.images.outputs.sdk }}"
COMPONENT = ("${{ inputs.drill == 'missing-results' && 'true' || 'sh ci/run-level.sh component' }}",
             "sh ci/run-level.sh component")


def jobs(name: str) -> dict[str, list[str]]:
    """Each job of a workflow: its lines without comments."""
    text = (WORKFLOWS / name).read_text(encoding="utf-8").split("\njobs:\n")[1]
    found: dict[str, list[str]] = {}
    for line in text.splitlines():
        if not line.strip() or line.lstrip().startswith("#"):
            continue
        if match := re.fullmatch(r"  ([\w-]+):", line):
            current = found.setdefault(match[1], [])
        else:
            current.append(line)
    return found


def compared(lines: list[str]) -> list[str]:
    """The job without what differs, and without which revision of a shared workflow runs."""
    kept, skipping = [], ""
    for line in lines:
        if line in (f"    needs: {IMAGES}", PREPARED) or line.startswith("      image: ubuntu:24.04@"):
            continue
        indent = len(line) - len(line.lstrip())
        if skipping and indent > len(skipping) - len(skipping.lstrip()):
            continue
        skipping = ""
        match = re.match(r" {6}([\w-]+):", line)
        if (match and match[1] in DIFFERENT) or line == "      - name: Blackhole hosts":
            skipping = line
            continue
        line = line.replace(*COMPONENT).replace(f"needs: [{IMAGES}, ", "needs: [")
        kept.append(re.sub(r"(shreyasajj/ci/\S+?)@.*", r"\1", line))
    return kept


class OutageDrill(unittest.TestCase):
    maxDiff = None

    def setUp(self) -> None:
        self.ci, self.drill = jobs("ci.yml"), jobs("neon-outage.yml")

    def test_the_drill_runs_the_jobs_of_ci(self) -> None:
        self.assertEqual(list(self.drill), list(JOBS.values()))
        self.assertIn(f"    needs: [{', '.join((IMAGES, *TESTS))}]", self.ci[REPORT])
        for ours, theirs in JOBS.items():
            with self.subTest(ours):
                self.assertEqual(compared(self.drill[theirs]), compared(self.ci[ours]))

    def test_no_job_with_tests_can_reach_neon_or_use_a_cache(self) -> None:
        for name in TESTS:
            with self.subTest(name):
                text = "\n".join(self.drill[name])
                if "uses: shreyasajj/ci/.github/workflows/" in text:
                    self.assertRegex(text, r"blackhole-hosts: [&*]hosts")
                else:
                    self.assertRegex(text, r"steps:\n      - name: Blackhole hosts\n"
                                     r"        uses: shreyasajj/ci/actions/blackhole-hosts@[0-9a-f]{40}.*\n"
                                     r"        with:\n          hosts: \*hosts\n")
                self.assertNotIn("cache", "\n".join(compared(self.drill[name])).replace("ccache", ""))
                self.assertNotIn("compiler-cache:", text)
        # The domain ci.yml forbids, which this file therefore does not spell out.
        forbidden = self.ci["ci"][self.ci["ci"].index("      forbid-hosts: |") + 1].strip()
        for host in (forbidden, f"origin.{forbidden}", "files.kde.org"):
            self.assertIn(f"        {host}", self.drill["ci"])

    def test_the_drill_runs_in_the_image_ci_falls_back_to(self) -> None:
        fallback = next(line.split(": ", 1)[1] for line in self.ci[IMAGES] if "fallback: " in line)
        self.assertIn(PREPARED, self.ci["package"])
        self.assertIn(f"      image: {fallback}", self.drill["package"])
        self.assertNotIn(IMAGES, self.drill)

    def test_the_drill_holds_no_rights_to_write(self) -> None:
        self.assertNotIn(": write", "\n".join(sum(self.drill.values(), [])))


if __name__ == "__main__":
    unittest.main()
