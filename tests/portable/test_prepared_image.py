"""The prepared image of the release tools (ci/sdk.Dockerfile) is ci/setup-sdk.sh, run earlier, and
nothing else: the same base image, the same file, and a job can tell whether it is this revision's.
The release itself never runs in it."""

from __future__ import annotations

import hashlib
import os
import re
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
CI = ROOT / "ci"
WORKFLOWS = ROOT / ".github" / "workflows"
PINNED = r"ubuntu:24\.04@sha256:[0-9a-f]{64}"
NAME = "ghcr.io/plasma-bigscreen-suite/plasma-glance-sdk"


def job(workflow: str, name: str) -> str:
    """The text of one job of a workflow."""
    text = "\n" + (WORKFLOWS / workflow).read_text(encoding="utf-8").split("\njobs:\n")[1]
    return re.split(r"\n  [\w-]+:\n", text.split(f"\n  {name}:\n")[1])[0]


class PreparedImage(unittest.TestCase):
    def setUp(self) -> None:
        self.dockerfile = (CI / "sdk.Dockerfile").read_text(encoding="utf-8")
        self.inputs = hashlib.sha256((CI / "setup-sdk.sh").read_bytes() + (CI / "sdk.txt").read_bytes())

    def setup(self, marker: str) -> subprocess.CompletedProcess[str]:
        """ci/setup-sdk.sh where the image says `marker` of itself, and nothing can be installed."""
        with tempfile.TemporaryDirectory() as tmp:
            stubs = Path(tmp, "bin")
            stubs.mkdir()
            Path(stubs, "apt-get").write_text("#!/bin/sh\necho \"apt-get $*\"\nexit 7\n", encoding="utf-8")
            Path(stubs, "apt-get").chmod(0o755)
            Path(tmp, "marker").write_text(marker, encoding="utf-8")
            env = {"PATH": f"{stubs}:{os.environ['PATH']}", "CI_SDK_MARKER": str(Path(tmp, "marker"))}
            return subprocess.run(["sh", str(CI / "setup-sdk.sh")], env=env, capture_output=True, text=True,
                                  check=False, cwd=tmp)

    def test_the_image_of_this_revision_needs_nothing(self) -> None:
        done = self.setup(self.inputs.hexdigest() + "\n")
        self.assertEqual(done.returncode, 0, done.stdout + done.stderr)
        self.assertIn("prepared image, built from this file", done.stdout)
        self.assertNotIn("apt-get", done.stdout)

    def test_any_other_image_installs_everything(self) -> None:
        for marker in ("", "0" * 64 + "\n"):
            with self.subTest(marker):
                done = self.setup(marker)
                self.assertEqual(done.returncode, 7, done.stdout + done.stderr)
                self.assertIn("no prepared image of this file", done.stdout)
                self.assertIn("apt-get update", done.stdout)

    def test_the_image_is_the_release_base_after_the_setup_file(self) -> None:
        bases = re.findall(r"^FROM (\S+)$", self.dockerfile, re.MULTILINE)
        self.assertEqual(len(bases), 1)
        self.assertRegex(bases[0], PINNED)
        self.assertIn(f"      image: {bases[0]}\n", job("ci.yml", "build"))
        self.assertIn(f"          fallback: {bases[0]}\n", job("ci.yml", "images"))
        self.assertEqual(re.findall(r"^COPY (.+)$", self.dockerfile, re.MULTILINE),
                         ["setup-sdk.sh sdk.txt /opt/ci-sdk/"])
        self.assertIn("sh /opt/ci-sdk/setup-sdk.sh", self.dockerfile)
        # The hash the file leaves is of what the image copied.
        self.assertIn('inputs=$(cat "$here/setup-sdk.sh" "$here/sdk.txt" | sha256sum',
                      (CI / "setup-sdk.sh").read_text(encoding="utf-8"))

    def test_only_a_digest_names_the_image(self) -> None:
        lines = [line for line in (CI / "sdk-image.txt").read_text(encoding="utf-8").splitlines()
                 if line and not line.startswith("#")]
        self.assertLessEqual(len(lines), 1)
        for line in lines:
            self.assertRegex(line, rf"^{re.escape(NAME)}@sha256:[0-9a-f]{{64}}$")
        self.assertIn(f"      image: {NAME}\n", job("images.yml", "sdk"))

    def test_the_release_is_not_built_in_it(self) -> None:
        for workflow, name in (("ci.yml", "build"), ("neon-outage.yml", "package")):
            with self.subTest(workflow):
                text = job(workflow, name)
                self.assertNotIn("images", text)
                self.assertRegex(text, rf"    container:\n      image: {PINNED}\n")
        build = job("ci.yml", "build")
        self.assertIn("run: apt-get update && apt-get install", build)
        self.assertNotIn("needs.images", build)
        self.assertIn("    needs: images\n", job("ci.yml", "package"))

    def test_only_the_default_branch_pushes_and_a_pull_request_proposes(self) -> None:
        text = (WORKFLOWS / "images.yml").read_text(encoding="utf-8")
        self.assertIn("push: ${{ github.event_name != 'pull_request' }}", job("images.yml", "sdk"))
        self.assertEqual(text.count("packages: write"), 1)
        self.assertNotIn("contents: write", text)
        self.assertIn("if: needs.sdk.outputs.pushed == 'true'", job("images.yml", "propose"))


if __name__ == "__main__":
    unittest.main()
