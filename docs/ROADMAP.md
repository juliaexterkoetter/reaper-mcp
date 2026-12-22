# Roadmap and acceptance status

## Implemented for 0.1.0-alpha.1

Architecture/ADRs; official MCP SDK foundation; test-only mock bridge; Windows
native extension and authenticated local bridge; projects/tracks/items/takes/
transport/FX; markers/regions; existing-envelope points; experimental render;
environment discovery; installer; official Codex registration and doctor;
Python/native/frozen/Setup CI; standalone Windows packaging and release workflow.
The tool catalog currently contains 71 tools, including process health/version.
See MCP_TOOLS.md for exact behavior rather than inferring support from area names.

## Stable-release gate

Complete docs/ACCEPTANCE.md on Windows with real REAPER, Codex and actual plugins.
Record readback, Undo, save/reopen, reconnect and installer lifecycle outcomes.
Audio-item, automation and render acceptance must establish host semantics not
covered by substituted SDK functions. Keep the release marked alpha until this
gate is met; native compilation and fixture tests alone are insufficient.

## Planned

- FX-chain/track-template application, plugin/render presets, master/input/take FX
  and nested FX containers.
- FX envelope point writes with generic parameter-unit handling, other envelope types and automation-item pools.
- MIDI recording, quantizing and notation (score) events.
- Wider render modes, audio-result verification and
  localization beyond the conservatively checked built-in render action.
- Spectrum/silence analysis, analysis of non-WAV or surround audio and opt-in semantic mixing workflows.
- Video after audio workflows are validated.
- macOS/Linux/native ARM, selection between several REAPER processes.
- Signed releases and a verified automatic updater; `update` currently provides
  a download link only.

Continue in isolated feature branches, validate and merge before starting the
next feature. Do not expose placeholder tools or describe planned behavior as
supported.
