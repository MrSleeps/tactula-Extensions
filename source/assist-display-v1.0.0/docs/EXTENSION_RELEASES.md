# Signed Tactula Extensions (protocol v1)

The official V3 catalogue is hosted in [MrSleeps/tactula-Extensions](https://github.com/MrSleeps/tactula-Extensions).

- S3: `https://raw.githubusercontent.com/MrSleeps/tactula-Extensions/main/catalogue.json`
- P4: `https://raw.githubusercontent.com/MrSleeps/tactula-Extensions/main/catalogue-esp32p4.json`

## Release workflow

1. Merge tested changes into this development repository's `main`.
2. In Firmware Builder, select the module and create a coordinated release using a new semantic version. Use the firmware SDK branches intended for the release. All supported architectures must build successfully from the same module source commit.
3. Test the binaries on hardware. Publish all targets with the minimum compatible firmware required by the module and its SDK capabilities. For Cameras 1.0.0 set the minimum compatible firmware to `3.1.0` on every target; do not use `3.0.0` for modules requiring the new ordered widget entity-list capability.
4. The builder stages the exact source, SDK and build scripts, compiled architecture-specific binaries, signed manifests and updated signed catalogues in a fresh checkout of the public repository. It pushes one commit per module release. It retains the previous release directories and tags.

The publisher verifies the ELF identity, ABI, architecture, size and SHA-256, and checks the signing key matches the firmware trust anchor. The signing key stays outside both repositories. Never commit keys or private inputs. Existing signed catalogue sequence floors, revocations and reserved versions are migrated once from the old distribution checkout. No Gitea access is needed by devices using the new catalogue.

## Protocol

A signed envelope contains an exact JSON payload string and a hex DER ECDSA-SHA256 signature. Verify the exact payload bytes, not a reserialized object. A release manifest binds ID, architecture, ABI, minimum firmware, sequence, download URL, size and SHA-256. A catalogue contains signed release envelopes and revocation hashes, with a monotonically increasing catalogue sequence. V3 catalogues do not expire; the legacy expiry field is retained for compatibility. All downloads require verified TLS and matching signed hashes. Never replace a published binary at its existing path or reuse a version.

Each release module declares its supported hardware in `extension.json` using `boards`: `jc3248w535`, `jc8012p4a1c`, and/or `waveshare_7b`. The publisher signs the subset matching each ELF architecture; firmware hides and rejects incompatible entries. Voice Assist declares only `waveshare_7b`. Architecture compatibility alone is not sufficient.
