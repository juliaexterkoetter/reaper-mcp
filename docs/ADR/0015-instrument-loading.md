# 15: Loading instruments through presets and templates

## Context
The host can add a sampler such as Kontakt, but its API cannot tell the plugin to
open an instrument file. Driving the plugin window would depend on its version,
language and screen position. REAPER already saves a plugin together with its
state in presets, FX chains and track templates.

## Decision
Apply those saved states. Presets are selected by name or index. FX chains and
track templates are addressed relative to REAPER's own resource folders; absolute
paths, parent segments, links leading outside and other file types are refused.
Main_openProject receives only a verified .RTrackTemplate path, the documented form
that adds tracks; any other file could replace the open project. Report the FX or
tracks that really appeared and fail when none did.

## Alternatives
Simulated clicks or shortcuts were rejected as unreliable and close to a generic
action tool (ADR 5). Editing plugin state chunks would need undocumented formats.

## Consequences
The user saves each instrument once in REAPER. A slow sampler can exceed the client
timeout although it finishes loading, so state must be read before any retry.
Accepting an FX-chain file name in TrackFX_AddByName is not described in the pinned
SDK text and must be confirmed on a real host; it fails closed otherwise. Behavior is
fixture-tested only.

Sources: TrackFX_*Preset*, TrackFX_AddByName and Main_openProject in the pinned SDK.
