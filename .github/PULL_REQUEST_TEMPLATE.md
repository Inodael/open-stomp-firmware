## What and why

<!-- What does this change, and why? Link the issue ("Fixes #123"). Bigger features: open an issue first to agree on a plan. -->

## Testing

<!-- What you ran, and whether you tried it on a pedal (which one). -->

## Checklist

- [ ] `tests/run_all.sh` passes (see CONTRIBUTING.md, "Running the tests")
- [ ] `tools/guide_screens.py --check` passes, or the guide's pictures are regenerated
- [ ] The user guide (`docs/guide/`) is updated, if players would notice the change
- [ ] A changed behaviour has a setting that brings back the old way
- [ ] `BUILD` in `firmware/version.mk` is left alone (the maintainer sets it)
