---
name: code-review
description: Review PD10 pull requests, firmware changes, CI failures and regressions before merge.
---
Read AGENTS.md, the development skill and docs/COPILOT-QUALITY-GATE-PL.md. Inspect the complete diff against merge base, callers, tests and packaging. Run python3 tools/pd10-quality.py. Report severity, file, line, failure scenario and fix. Verify CI for the exact revision. Preserve offline alarm priority, bounded network operations, PCM ownership, WLAN fallback, SD/USB ownership, eMMC bounds and Recovery limit 6291456 bytes. Never weaken tests or claim hardware success from mocks.
