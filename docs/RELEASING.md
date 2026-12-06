# Releasing firmware

Releases are cut from CI on a `v*` tag. The workflow builds both V17 profiles
twice (determinism), runs the host suite, assembles the packages with
corresponding source and notes, and publishes an experimental GitHub
pre-release. It never opens or writes a pedal.

## Cut a release

1. Make sure `main` is green locally:

   ```sh
   make setup
   make test PYTHON=.venv/bin/python
   ```

2. Build and inspect both profiles (passthrough first, then granular):

   ```sh
   make firmware MODE=passthrough VERSION=v0.4.0
   make firmware MODE=granular VERSION=v0.4.0
   make release VERSION=v0.4.0
   ```

   `artifacts/release/` then holds both `.fwsc` packages, per-profile
   manifests/checksums/loader logs, the corresponding source tarball,
   `RELEASE-SOURCE.json` and `RELEASE-NOTES.md`.

3. Optionally refresh the browser installer pin (`installer/check.js`) with the
   granular package hash and source hash printed above, then commit.

4. Tag and push:

   ```sh
   git tag v0.4.0
   git push origin main
   git push origin v0.4.0
   ```

The `publish` job creates a **pre-release**. Flipping it (or the repository)
public requires the distribution/licence review for donor-derived packages
noted in `docs/FIRMWARE.md`. Flashing still needs the supervised pilot gates in
`docs/HARDWARE.md`.
