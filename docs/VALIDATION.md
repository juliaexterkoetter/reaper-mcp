# Validation scope

The automated suite is intentionally separated into different evidence levels.
A passing fixture test is not described as a real REAPER test.

| Level | What runs | What it establishes |
|---|---|---|
| Python unit | Models, policies, catalog routing, units, paths, installer ownership/rollback, Codex conflicts, diagnostics | Validation and application behavior under controlled inputs |
| Python integration | Actual loopback sockets and actual MCP stdio subprocess/client | Framing, authentication, timeouts, error handling, protocol startup |
| Native CTest | Windows MSVC binaries with substituted SDK function pointers | Bridge lifecycle and adapter orchestration, item trim, render isolation |
| Frozen executable | Real packaged executable + official MCP client and installed Codex CLI | Bundle completeness, registration, reinstall, diagnosis and cleanup |
| Setup lifecycle | Actual compiled Inno installer and uninstaller on Windows CI | Distribution installation/removal with paths containing spaces |
| Disposable real host | Actual REAPER 7.84 on a Windows runner, started by the opt-in `Real REAPER` workflow | Tool results checked through ReaScript, Undo and files; scope below |
| Real host E2E | Opt-in read-only test, acceptance checklist and local MCP runs | Limited actual REAPER behavior; scope below |

Synthetic PE headers used in installer smoke tests are installation fixtures,
not runnable REAPER binaries. No test fixture is reachable from production tools.

CI also runs Ruff lint/format, strict mypy, Python wheel/sdist builds and native
CMake/CTest. The release workflow reruns validation before publishing artifacts.
See [Actions](https://github.com/juliaexterkoetter/reaper-mcp/actions) for exact
commit/run evidence and [Acceptance](ACCEPTANCE.md) for the remaining host checks.

Dependency versions are constrained, and resolved release build dependencies
are attached alongside SHA-256 checksums. Real host compatibility is limited to
the documented x64 REAPER API baseline until acceptance testing expands it.

Loudness tests synthesize signals modelled on EBU Tech 3341 cases 1 and 3, Tech
3342 case 1 and a 45-degree quarter-rate tone for true peak. They are generated
in the test, not the official EBU files. During development, three synthetic
programmes (44.1, 48 and 96 kHz) were also compared with FFmpeg `ebur128`:
integrated loudness and range agreed within 0.1 LU and true peak within 0.2 dB.
This is agreement with a reference tool, not a compliance certification.

## Disposable real-host workflow — 2026-12-22

`.github/workflows/real-host.yml` downloads REAPER 7.84/x64 from its publisher,
checks its SHA-256, extracts it as a portable copy, installs the freshly compiled
extension and starts it with two projects at different tempos. It runs on demand
and on `test/real-host*` branches, never as part of ordinary CI. REAPER runs under
its evaluation terms and is not redistributed. First-run questions are declined; the
licensing reminder is left untouched. Every tool call goes through the MCP server and
the native bridge. A script inside REAPER plays the user's part and reads state
independently of the bridge.

The 12 checks cover edits, Undo and envelopes in a tab that is not visible, a user
changing tabs, refusal to switch tabs during playback, one named undo step for each
of the edit tools exercised (visible and hidden project), MIDI round trips and
version conflicts, a 1000-note batch, ReaEQ presets, an FX chain and a track
template with ReaSynth, a hidden-project render whose first sound falls at the
expected musical time, its loudness result, cancelling a long render, Save As and
ID expiry when a tab opens another file.

They do not cover third-party plugins or samplers, audio hardware, recording,
installation by Setup, other REAPER versions or perceptual quality.

## Local real-host validation — 2026-11-16

Environment: Windows x64, REAPER 7.84/x64, development Python MCP server and a
freshly compiled DLL copied only into a dedicated REAPER resource profile.
The disposable project was derived from the acceptance fixture and supplied
with a one-second synthetic tone. The personal installation was not replaced.
Each write required the disposable project path, session identity and bridge
PID matching the dedicated process. Undo, save and render used explicit client
approvals under the unchanged `confirm-destructive` policy.

The initial render failure was reproduced through MCP. Temporary native
inspection established a trailing semicolon in a single-entry `RENDER_TARGETS`
list after overrides. Correcting that exposed a second restoration failure:
the host resolved `RENDER_SRATE=0` to 44100. Both have native regression coverage.
The final focused render passed with 44,100 stereo frames, 24-bit PCM, one second
at 44.1 kHz, complete frame payload and nonzero PCM peak/RMS. Its path was inside
the reserved directory and exposed render settings matched their pre-render
values. Native tests separately check all three string overrides and the sample
rate on success and failure. These checks do not certify arbitrary plugins,
formats, cancellation behavior or perceptual audio quality.

Production checks: Ruff lint/format, strict mypy (28 source files), Python tests
(159 passed, 2 skipped), wheel/sdist build, MSVC Release build and all four CTest
executables passed. The native render executable exercises 18 cases. The Python
skips are not host-test passes. Standalone installation on a clean workstation
and broader client/plugin acceptance remain outstanding.

Raw responses, screenshots, logs, disposable media and the local Python QA
executor are intentionally not distributed with this change. Screenshots are
supplemental: repeated hashes can represent an unchanged view; PNG integrity
alone does not prove that a parameter change is visible. Functional claims rely
on actual MCP calls and subsequent state/file verification.

The subsequent full run passed all 33 scenarios in one isolated run:
metadata/reads, volume/pan, mute/unmute, solo/unsolo, track creation/rename,
Undo, save/reopen, item move/split, a Cockos ReaEQ parameter, an existing volume
envelope point, marker creation, invalid-GUID/confirmation checks and WAV
rendering. Takes were inspected only; take mutation is not implemented. The
run recorded no BRIDGE_TIMEOUT; this does not establish that previous timeout
causes are eliminated in all environments. Initial dialogs can block the native
timer, and long renders can still delay status reads.
