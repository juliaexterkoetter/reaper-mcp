# 12: Envelope creation

## Context
Automation points need an envelope, and a new track has none. The official API
creates FX parameter envelopes directly (GetFXEnvelope) but offers no function
for track volume or pan envelopes.

## Decision
Use GetFXEnvelope for FX parameters. For volume and pan, run one of four fixed
built-in actions after checking its full English description at runtime, as ADR 6
does for rendering. Look for the envelope first: the actions are toggles and
would hide an existing one. Select only the target track during the action and
restore the selection afterwards. Confirm the envelope exists before reporting
success. Existing envelopes are only activated and shown, never replaced.

## Alternatives
Rewriting the track state chunk would reload plugins and can exceed practical
sizes with samplers. A generic action tool stays rejected (ADR 5).

## Consequences
Localized builds fail closed. REAPER preferences still decide details such as
separate lanes and trim behavior. Points on FX envelopes stay read-only, since
their native ranges need separate unit handling.

Sources: GetFXEnvelope, GetTrackEnvelopeByChunkName and GetSetEnvelopeInfo_String
in the pinned SDK. Action IDs and names were cross-checked with the public OSARA
key map, https://github.com/jcsteh/osara ; no code was copied.
