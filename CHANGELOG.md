# Changelog

## Unreleased

- Update PyJWT, opentelemetry-api, setuptools and pip past published vulnerabilities.
- Add `reaper_save_project_as` with an explicit local-path, extension and
  overwrite policy, verified on disk. Media copying is not performed. Covered by
  native fixture tests; real-host acceptance is outstanding.
- Fix isolated rendering on REAPER 7.84 when the single target list ends in a
  semicolon; retain rejection of empty/multiple targets, outside destinations
  and existing files.
- Restore the original render sample rate after the host action resolves an
  automatic rate, including failure paths; extend native isolation regressions.
- Report render progress (elapsed time, bytes, estimated WAV percentage) and add
  `reaper_cancel_render`. During a render the bridge answers only these two
  operations. Fixture-tested; real render-window behavior awaits acceptance.
- Add `reaper_analyze_loudness` and `reaper_get_loudness_analysis`: LUFS, loudness
  range, sample peak and true peak of mono/stereo WAV files, tested with
  EBU-style signals. Analysis runs in slices without blocking REAPER.
- Add `reaper_create_track_envelope` (volume/pan, normal and pre-FX) and
  `reaper_create_fx_envelope`. Envelope reads now include `active` and `visible`.
  Fixture-tested; real-host acceptance is outstanding.
- Accept any open project tab by its `project_id`, so separate sessions can work in
  different tabs. IDs now expire when a tab shows another file, and render and
  loudness results are kept per project. Fixture-tested; real-host acceptance is
  outstanding.
- Add MIDI items, notes and control changes in quarter-note positions, with version
  checks before update or deletion, and `reaper_get_musical_position`.
  Fixture-tested; real-host acceptance is outstanding.
- Add FX presets, FX-chain and track-template loading, so saved samplers can be used
  with their instruments. Fixture-tested; real-host acceptance is outstanding.
- Fix MIDI positions in a project that is not the visible tab: REAPER converts
  quarter notes with the visible project's tempo map. Found on a real host.
- Fix missing undo points after MIDI item, note and control-change edits and after a
  new FX envelope, where Undo reverted earlier work instead. Found on a real host.
- Fix rendering of a project that is not the visible tab, and answer REAPER's
  question after a cancelled render, keeping the partial file. Found on a real host.
- Add an opt-in workflow that runs 12 checks against a disposable REAPER 7.84 on
  Windows. It covers the entries above marked as outstanding, within the scope in
  docs/VALIDATION.md; third-party plugins remain unverified.
- Wait up to 50 seconds for operations that can load large samplers, and keep other
  sessions' requests alive while REAPER is blocked by such a load.
- Keep answers readable when a plugin or preset name is not valid UTF-8, and report
  unexpected host failures as INTERNAL_ERROR instead of INVALID_PARAMETER.
- Refuse to share the local bridge port with another process.
- Document limited local real-host validation without changing alpha status or
  claiming general plugin, audio-quality or clean-machine installer acceptance.

## 0.1.0-alpha.1 — 2026-09-17

Initial public Windows x64 alpha targeting REAPER 7.80+.

- Official MCP stdio server with typed tools and separate native policy checks.
- Authenticated bounded loopback bridge and exclusive instance lifecycle.
- Project, track, item, take, transport, track FX, marker/region and existing
  envelope-point operations with stable identifiers and native Undo where applicable.
- Environment/plugin/resource discovery and experimental isolated render jobs.
- Per-user native installation with private ACLs, ownership manifest and repair.
- Official Codex CLI registration, doctor/status/version/logs and release guidance.
- Python/native tests, standalone Windows executable, Inno Setup packaging and CI.

Real REAPER/Codex/plugin acceptance remains outstanding. Save As, preset
application, audio analysis, semantic mixing, video and non-Windows runtime are
planned, not supported in this alpha.
