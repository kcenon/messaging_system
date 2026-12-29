"""Read-only PR gate for the private macOS controller. Runs on Linux."""
import json
import os
from pathlib import Path
import subprocess
import time

CONTEXT = "kcenon/macos-isolated"
REPO_NAME = "messaging_system"
SUCCESS = "1 suite passed and 1 isolated runner removal verified"


def api(path):
    return json.loads(subprocess.check_output(
        ["gh", "api", f"repos/{os.environ['GITHUB_REPOSITORY']}/{path}"], timeout=40))


def result(statuses, owner_id, number, merge):
    # GitHub returns newest first. Never fall back to a previous success.
    latest = next((s for s in statuses if s["context"].casefold() == CONTEXT), None)
    if latest is None:
        return "missing"
    if (latest.get("creator") or {}).get("id") != owner_id:
        raise SystemExit("Latest macOS status was not published by the repository owner")
    prefix = f"PR #{number} merge {merge} - "
    description = latest.get("description") or ""
    if not description.startswith(prefix):
        return "missing"
    if latest["state"] == "success" and description == prefix + SUCCESS:
        return "success"
    if latest["state"] == "pending":
        return "pending"
    raise SystemExit("Local macOS testing or cleanup failed or the receipt is invalid")


def verify(event, merge):
    number, pr = event["number"], event["pull_request"]
    repo = event["repository"]
    if ((pr["head"]["repo"] or {}).get("id") != repo["id"]
            or (pr["base"]["ref"] != "develop" and
                (pr["base"]["ref"], pr["head"]["ref"]) != ("main", "develop"))):
        raise SystemExit("Use a reviewed in-repository branch and promote develop to main")
    head = pr["head"]["sha"]
    command = f"kcenon-ci run --repo {REPO_NAME} --pr {number} --merge-sha {merge} --publish"
    print(f"Review the merge candidate, then run on the trusted Mac\n{command}", flush=True)
    start = time.monotonic()
    while True:
        statuses = api(f"commits/{head}/statuses?per_page=100")
        state = result(statuses, repo["owner"]["id"], number, merge)
        if state == "success":
            current = api(f"pulls/{number}")
            if (current["state"] != "open" or current["draft"] or current["merged"]
                    or current["head"]["sha"] != head or current["base"]["sha"] != pr["base"]["sha"]
                    or current["merge_commit_sha"] != merge):
                raise SystemExit("The PR changed. Test the current merge candidate.")
            print(f"Verified {CONTEXT} for PR #{number} at {merge}. {SUCCESS}.", flush=True)
            return
        # Release the Linux runner early when no operator has started the Mac.
        if time.monotonic() - start >= (600 if state == "missing" else 9000):
            raise SystemExit(f"No verified result. Run {command} and re-run this check.")
        time.sleep(30)


if __name__ == "__main__":
    verify(json.loads(Path(os.environ["GITHUB_EVENT_PATH"]).read_text(encoding="utf-8")),
           os.environ["GITHUB_SHA"])
