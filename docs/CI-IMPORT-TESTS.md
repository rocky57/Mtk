# Historical CI import checks — v32.4.3

- Recovery mode: full newc payload, exact legacy MTK packer, strict 6 MiB gate; no eMMC state authorization.
- Cache helper: content change, binary corruption, failed-command retry and separate Recovery tree (local fixtures).
- Real v05 template validated by `boot_format.py`; single-image artifact staging tested using that template as a fixture, not a newly compiled ARM image.
- YAML parsed, shell syntax and wrapper reconstruction checked.
- The full target build, actual SquashFS and hardware behavior still require GitHub Actions / PD10.

Original logs and full source ZIPs are in the private backup. A local fixture PASS does not certify target hardware.

Current validation: [VALIDATION-v32.6.md](VALIDATION-v32.6.md).
