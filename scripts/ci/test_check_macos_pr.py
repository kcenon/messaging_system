"""Contract tests for isolated local macOS PR verification."""
from pathlib import Path
import re
import runpy
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
WORKFLOWS = ROOT / ".github" / "workflows"
GATE_WORKFLOW = WORKFLOWS / "local-macos.yml"
CHECK_SCRIPT = ROOT / "scripts" / "ci" / "check_macos_pr.py"
RECIPE = ROOT / "scripts" / "ci" / "macos-arm64.yml"
EXPECTED_SUITES = ('regression',)
TAG_ONLY_WORKFLOWS = {"release.yml", "release-template.yml"}
MACOS_RUNNER_RE = re.compile(r"\bmacos-(?:latest|13|14|15|26)\b")
PRIVILEGED_RE = re.compile(r"(^|[;&|\s])(sudo|brew\s+(install|link|upgrade|unlink))\b")


class LocalMacOSGateContractTests(unittest.TestCase):
    def test_no_hosted_macos_or_self_hosted_in_pr_branch_or_scheduled_workflows(self):
        for wf in sorted(WORKFLOWS.glob("*.y*ml")):
            text = wf.read_text(encoding="utf-8")
            self.assertNotIn("self-hosted", text, f"{wf.name} must not use self-hosted runners")
            if wf.name in TAG_ONLY_WORKFLOWS:
                header = text.split("\njobs:", 1)[0]
                self.assertNotIn("pull_request:", header, f"{wf.name} must not trigger on pull_request")
                self.assertNotIn("schedule:", header, f"{wf.name} must not trigger on schedule")
                self.assertNotIn("branches:", header, f"{wf.name} must not trigger on branch pushes")
                continue
            for lineno, raw in enumerate(text.splitlines(), 1):
                stripped = raw.strip()
                if (not stripped or stripped.startswith("#")
                        or stripped.startswith("name:")
                        or stripped.startswith("echo ")):
                    continue
                self.assertIsNone(
                    MACOS_RUNNER_RE.search(stripped),
                    f"{wf.name}:{lineno} allocates a hosted macOS runner: {stripped}",
                )

    def test_local_macos_workflow_is_read_only_linux_gate(self):
        gate = GATE_WORKFLOW.read_text(encoding="utf-8")
        self.assertIn("pull_request:\n    branches: [develop, main]", gate)
        self.assertIn("contents: read", gate)
        self.assertIn("statuses: read", gate)
        self.assertIn("pull-requests: read", gate)
        self.assertNotIn(": write", gate)
        self.assertIn("runs-on: ubuntu-24.04", gate)
        self.assertIn("scripts/ci/test_check_macos_pr.py", gate)
        self.assertIn("scripts/ci/check_macos_pr.py", gate)

    def test_macos_recipe_has_expected_suites_and_no_privileged_commands(self):
        recipe = RECIPE.read_text(encoding="utf-8")
        for suite in EXPECTED_SUITES:
            self.assertIn(f"\n  {suite}:\n", recipe)
        for lineno, raw in enumerate(recipe.splitlines(), 1):
            stripped = raw.strip()
            if not stripped or stripped.startswith("#"):
                continue
            self.assertIsNone(
                PRIVILEGED_RE.search(stripped),
                f"{RECIPE.name}:{lineno} must not mutate system/Homebrew: {stripped}",
            )

    def test_gate_requires_latest_owner_receipt_for_exact_merge(self):
        gate = runpy.run_path(str(CHECK_SCRIPT))
        merge = "3" * 40
        success_desc = f"PR #77 merge {merge} - {gate['SUCCESS']}"
        status = dict(
            context="kcenon/macos-isolated",
            creator={"id": 42},
            state="success",
            description=success_desc,
        )
        result = gate["result"]
        self.assertEqual(result([status], 42, 77, merge), "success")
        self.assertEqual(result([], 42, 77, merge), "missing")
        self.assertEqual(result([status], 42, 77, merge[:12] + "4" * 28), "missing")
        self.assertEqual(result([status], 42, 78, merge), "missing")
        self.assertEqual(result([dict(status, state="pending"), status], 42, 77, merge), "pending")
        for change in (
            {"creator": {"id": 17}},
            {"state": "error"},
            {"state": "failure"},
            {"description": f"PR #77 merge {merge} - suites only"},
        ):
            with self.subTest(change=change), self.assertRaises(SystemExit):
                result([dict(status, **change), status], 42, 77, merge)

    def test_gate_rechecks_live_pr_and_times_out_without_proof(self):
        gate = runpy.run_path(str(CHECK_SCRIPT))
        verify = gate["verify"]
        merge = "3" * 40
        repo = dict(id=9, owner={"id": 42})
        pr = dict(
            base=dict(ref="main", sha="1" * 40),
            head=dict(ref="develop", sha="2" * 40, repo=repo),
            state="open",
            merged=False,
            draft=False,
            merge_commit_sha=merge,
        )
        event = dict(number=77, repository=repo, pull_request=pr)
        status = dict(
            context="kcenon/macos-isolated",
            creator={"id": 42},
            state="success",
            description=f"PR #77 merge {merge} - {gate['SUCCESS']}",
        )
        with patch.dict(verify.__globals__, api=lambda p: [status] if p.startswith("commits/") else pr):
            verify(event, merge)
            with self.assertRaises(SystemExit):
                verify(dict(event, pull_request=dict(pr, head=dict(pr["head"], repo={"id": 8}))), merge)
            with self.assertRaises(SystemExit):
                verify(dict(event, pull_request=dict(pr, base=dict(ref="main", sha="9" * 40))), merge)
        for rows, limit in (([], 600), ([dict(status, state="pending")], 9000)):
            with patch.dict(verify.__globals__, api=lambda _: rows), patch(
                "time.monotonic", side_effect=[0, limit]
            ):
                with self.assertRaises(SystemExit):
                    verify(event, merge)


if __name__ == "__main__":
    unittest.main()
