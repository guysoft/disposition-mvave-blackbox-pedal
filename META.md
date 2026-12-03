# Workflow

- User chose the name disposition-mvave-blackbox-pedal and a dedicated Git repo.
- Verify reference control behavior against the manual; use original implementation
  and artwork. Keep the reference product name out of source and commit messages.
- Separate firmware is desired; synth/Bluetooth work is a platform reference.
- User wants informative, attractive animations and explanations of controls.
- Build a real visualization foundation early, not unrelated decorative particles.
- Repository is local only: no remote creation, publication, commit or tag requested.
- User subsequently requested building flashable firmware. This authorizes source,
  offline target builds and validation, not a physical install.
- First target profile is V17; default output is a passthrough pilot.
- Synth BLE/Android evidence is a reuse reference; radio integration in this
  smaller application is deferred until its own audio path is qualified.
- User said "ok go" after the passthrough pilot proposal: prepare/adapt the
  supervisor and run read-only preflight. Before a physical install, obtain actual
  presence/MASTER-down/power/editor/phone confirmation. Scope is one passthrough
  pilot, not granular, automatic iteration, recovery or restoration.
- Keep platform reuse and hardware evidence distinct from new DSP evidence.
- Do not add pedal controls or menu options that do not exist on the reference
  pedal without explicit user approval first. Verify every new control against
  the reference manual before implementing, and cite the manual page that
  matches an approved one.
