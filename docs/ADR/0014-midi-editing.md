# 14: MIDI editing model

## Context
Musical ideas are written in beats and bars, while other tools use seconds. The
host identifies MIDI events by index, and indices move after every edit, also
when the user edits the same item by hand.

## Decision
Express MIDI positions as absolute project quarter notes and provide one read tool
to convert to seconds, measure, tempo and time signature. Work on the active take
of an existing item, identified by the item GUID; ticks stay internal.

Validate a whole batch before inserting anything. Refuse events outside the item,
which would exist without being heard. Update and delete need the `midi_version`
(MIDI_GetHash over all events) from the last read, and fail with MIDI_CHANGED.
Deletion also needs confirmation. Each call is one Undo step.

## Alternatives
Rewriting the complete event buffer with MIDI_SetAllEvts would be faster but can
damage event types this tool does not understand. Extending items automatically
would hide a layout change. Project state counters change on unrelated edits.

## Consequences
Batches are limited to 1000 events. Pooled (ghost) items share events, so an edit
is heard in every copy. In looped items only the first pass is listed. Recording,
quantizing, text and notation events are not covered. Behavior is fixture-tested;
real-host acceptance is outstanding.

Sources: MIDI_*, CreateNewMIDIItemInProj and TimeMap* in the pinned SDK.
