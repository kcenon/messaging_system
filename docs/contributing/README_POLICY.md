---
doc_id: "MSG-GUID-031"
doc_title: "README Editing Policy"
doc_version: "1.0.0"
doc_date: "2026-12-19"
doc_status: "Released"
project: "messaging_system"
category: "GUID"
---

# README Editing Policy

The repository README is a landing page. Keep instructions and limitations
accurate and place detailed guides and benchmark results in `docs/`, retaining
working links.

## Local checks

Run from the repository root with Python 3.9 or later:

```bash
python3 scripts/readme_lint.py README.md README.kr.md
python3 -m unittest discover -s scripts/tests -p 'test_readme_lint.py'
```

The linter uses the Python standard library and makes no network requests.
Any violation or unreadable input returns exit 1; invalid CLI arguments return
exit 2. Diagnostics include the file and source line. Documentation Audit runs
these checks on pull requests touching README or policy files.

## Landing-page rules

- At most 300 physical lines, including blanks and code fences. Do not pad
  content or pack prose lines together to manipulate the limit or density.
- In the first 20 physical lines, show `Status: active`, `maintenance`, or
  `experimental` and either `Source version: X.Y.Z` or a linked published release version.
- Keep a usable introduction, requirements, build/usage example, and guide links.
  Technical version numbers, RFC identifiers, ports, and configuration are allowed.
- Describe observable behavior rather than unsupported quality assertions. The
  linter checks English marketing/safety terms and common Korean equivalents.
- Put all measured performance, coverage, and migration percentages in the
  relevant evidence document, not the README. Source comments never exempt a
  figure, and inline code formatting does not exempt a prose claim.
- Only GitHub Actions workflow badges for this repository are allowed. Each image
  must reference an existing `.github/workflows/*.yml` or `*.yaml` file. Use
  ordinary links for license and external dashboards.

Density is `100 * matching source lines / total physical lines`. Density must not
exceed 1.0, and individual forbidden claims fail regardless of density so valid
landing pages have zero matching lines.

## Evidence and review

[Benchmark documentation](../BENCHMARKS.md) records measurement methodology, hardware/OS environment, commands, and baseline results.
Do not describe sanitizer jobs as proof of defect freedom without citing
workflow failure policies, exclusions, and suppressions.
