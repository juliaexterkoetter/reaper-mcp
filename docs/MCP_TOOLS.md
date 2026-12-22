# MCP tools

Tools accept a typed `params` object, except ping/server-info which take no
arguments. Native tools return `{"result": ...}`. Runtime errors are MCP tool
errors with a stable application code in the message. MCP annotations describe
intent; both Python and native code enforce policy independently.

Call `reaper_get_project` (visible tab) or `reaper_list_projects` first and pass
the `project_id` to project-bound tools. They act on exactly that tab, visible or
not, so two sessions can work in different tabs. PROJECT_CHANGED means the tab was
closed or shows another file. Project IDs are process-session scoped,
not persistent project GUIDs. They must not be cached across REAPER restarts.

| Tool | Access | Behavior |
|---|---|---|
| reaper_ping | read | MCP process health; not a REAPER connectivity check |
| reaper_get_server_info | read | MCP server and protocol version |
| reaper_get_project | read | Visible project, or the one given by `project_id`: name, path, ID and state |
| reaper_list_projects | read | Open project tabs; `active` marks the visible one |
| reaper_save_project | destructive | Save existing file with confirm=true |
| reaper_save_project_as | destructive | Save As to a new local .rpp with confirm=true |
| reaper_undo | destructive | Native Undo, including edits made outside MCP |
| reaper_redo | destructive | Native Redo |

`reaper_save_project` rejects a never-saved project instead of displaying a
Save As dialog; use `reaper_save_project_as` for the first save. It requires an
absolute local path ending in `.rpp` inside an existing directory. An existing
file produces OUTPUT_EXISTS unless `overwrite: true` is passed after explicit
user approval. A file open in another tab, a non-regular file, a network path or
a name reserved by Windows is always refused. The project keeps its session ID
and continues on the new file, like REAPER's own Save As. Media files are not
copied or moved. The result is checked on disk; SAVE_FAILED or SAVE_INCOMPLETE
means the destination must be inspected before trying again.

Confirmation is a client assertion after user approval, not cryptographic proof
of consent. Use read-only policy when edits must be technically impossible.

## Tracks

Implemented: list/get, create/delete/rename, set volume/pan, mute/unmute,
solo/unsolo. Exact names are accepted but duplicates return AMBIGUOUS_TRACK;
use returned GUIDs. `volume_db: null` means silence. `relative: true` applies a
delta in dB, e.g. -3. Relative changes from silence are rejected. Pan ranges
from -100 (left) to +100 (right). All changes use native Undo blocks. Track
creation appends to the given project. Deletion requires confirmation.
The master track is not included. Lists have a 2000-track safety ceiling.

## Media items

Implemented: paginated list/get, split/move/trim/delete, volume, fade-in/out.
Times are absolute project seconds except fade durations. Trim keeps only the
specified interval; it uses REAPER's native split operation, preserving MIDI,
source offsets and take playback-rate handling. Trimming the start changes the
retained GUID: always use the returned value. Locked items are rejected. Source
files are never deleted. Trim and delete require confirmation. Fade tools set
manual fades and disable the respective auto-fade. Partial host failures are
reported with an instruction to inspect or Undo; no fake atomic rollback.

## Takes

`reaper_list_takes` and `reaper_get_active_take` accept an item GUID. Results
include take GUID/name, source offset, playback rate and MIDI status. Empty
items have no active take (null); a list is limited to 1000 takes. Take mutation
and source file access are not exposed.

## MIDI

`reaper_get_musical_position` converts seconds to quarter notes and back, with
tempo, time signature and the limits of the measure. Other MIDI tools use absolute
project quarter notes: in 4/4 from the start, bar 2 begins at quarter 4.

`reaper_create_midi_item` creates an empty item. `reaper_list_midi_notes`,
`reaper_add_midi_notes`, `reaper_update_midi_note` and `reaper_delete_midi_notes`
work on the active take of the item. The `reaper_*_midi_cc` tools do the same for
control changes such as sustain (64), modulation (1) and expression (11); pitch bend
and other channel events are listed and can be deleted, but not created.

Up to 1000 events are accepted per call and all are validated first. Events outside
the item return OUTSIDE_ITEM. Update and delete require `expected_midi_version` from
the latest read; MIDI_CHANGED means the list is outdated. Pitch 60 is named C4 here,
and some instruments call the same note C3, so rely on the number. Pooled items share
their events. Notation, text events, quantizing and recording are not covered.

## Transport

Implemented: play, stop, pause, get play state, get/set edit cursor. Cursor
positions use seconds and do not seek playback unless explicitly requested.
Repeated pause calls do not resume playback. Transport is excluded from Undo.
Read-only policy blocks transport changes as well as project edits.

## FX

Implemented: installed-plugin discovery, track FX list/get/add/remove,
enable/disable/bypass, parameter list/get/set. Plugins must match an enumerated
identifier or unique exact name; no FXADD, arbitrary paths or chain loading.
FX instances use GUIDs; parameter indices are checked against current counts.
Parameters use normalized 0..1 because units/scales differ between plugins;
read the plugin-formatted value alongside the normalized value. Bypass and
disable both set REAPER's enabled flag to false. Top-level normal track FX only:
input/master/take FX and nested container children are planned. Plugin loading
can invoke plugin UI and depends on third-party plugin stability.

## Presets, FX chains and track templates

A sampler such as Kontakt cannot be told to open an instrument file through REAPER's
API. Save it once in REAPER with the instrument loaded, then load it from here:

- `reaper_list_fx_presets` and `reaper_set_fx_preset` read and apply REAPER presets of
  an FX already on the track. User preset names are listed; factory presets may only
  be reachable by index.
- `reaper_add_fx_chain` adds a saved `.RfxChain` to a track.
- `reaper_insert_track_template` inserts the tracks of a saved `.RTrackTemplate`.

Use the relative names given by `reaper_list_resource_presets`; other paths are
refused. The result lists what was really added. Large instruments may exceed the
client timeout and still finish: list tracks or FX before deciding anything.

## Markers and regions

List/create/update/delete are implemented using persistent GUIDs and the modern
REAPER marker API. This release targets REAPER 7.80 or later (the pinned SDK
baseline); older releases missing required APIs cannot load the extension.
Updates provide the complete name/time range; deletion requires confirmation.
Displayed marker numbers are informational, never identity selectors. Marker
colors and lanes are preserved when updating existing markers.

## Automation

List existing track envelopes and read paginated underlying points. Create and
update points in existing built-in volume/pan envelopes using dB/percentage,
with REAPER scaling conversion. Other envelope types are readable; generic FX
units and automation-item pools are not writable in this release. Deletion
operates on base points only and requires confirmation. Update/delete require
`expected_state_version` from the preceding envelope read, so stale indices
fail closed. Re-read after edits because sorting can change indices.

`reaper_create_track_envelope` creates a `volume`, `pan`, `volume_pre_fx` or
`pan_pre_fx` envelope and returns the GUID used by the point tools.
`reaper_create_fx_envelope` does the same for one parameter of a track FX, given
the FX GUID and parameter index; writing its points is still planned. If the
envelope already exists it is kept with its points: `created` is false, and
`activated` is true when it was bypassed or hidden and had to be enabled. Both
are Undo blocks. Point tools never create an envelope by themselves.

Track envelopes come from built-in REAPER actions whose English descriptions are
verified first; a localized build returns UNSUPPORTED_ENVELOPE_ACTION. The track
selection is restored afterwards. Mute, width, send and master envelopes are not
covered. Creating one in a background tab shows that tab for an instant; if the
visible project is playing or recording, ACTIVE_PROJECT_BUSY is returned instead.

## Render (experimental)

Read settings, set sample rate/channels, queue a render and inspect its status.
Rendering requires approval and reserves a new child directory under the
configured output directory (or `<project>/renders`). The filename is `render`
with the current format's extension. Existing files are never selected as
outputs; original output settings are restored. Supported execution is limited
to one master-mix output, project/custom/time-selection bounds, no secondary
format and no add-to-project. Other modes fail closed. The built-in action is
verified by its English description at runtime; localized descriptions that do
not match are rejected. No arbitrary action tool is exposed.

While a job runs, `reaper_get_render_status` adds `elapsed_seconds`,
`bytes_written` and `estimated_percent`. The percentage compares the file size
with the expected size of an uncompressed WAV (16, 24, 32 or 64 bits). It is
capped at 99 and is null for other formats, an unknown sample rate or a file not
created yet. Only status and cancel are answered during a render; every other
operation returns RENDER_ACTIVE.

`reaper_cancel_render` takes the `job_id`. It presses Cancel on the one window
REAPER opened for that render. If that window cannot be identified with
certainty, CANCEL_UNAVAILABLE is returned and nothing is pressed; cancel it in
REAPER instead. After a request the final state is `cancelled`, with the bytes
left on disk. Partial files are kept, never deleted: the bridge answers Yes when
REAPER asks whether to save the incomplete file.

The initial response is `queued`, not success. Native render may block REAPER's
timer; status calls can time out while busy. Retry read-only status later, never
repeat render.start on uncertainty. `output-produced` means a nonempty file was
observed, not that content/quality was verified; cancellation may leave a partial
file. Audition output. Jobs are session-local, and each
project keeps its own last job; `other_project_rendering` tells whether REAPER is
busy with another one. A background tab is shown while it renders; this is refused
with ACTIVE_PROJECT_BUSY while the visible project plays or records. Rendering/preset UX needs real
REAPER acceptance testing. Preset application remains planned.

## Loudness analysis

`reaper_analyze_loudness` starts a measurement and
`reaper_get_loudness_analysis` returns its progress, then its result. Omit
`path` to measure the last render that ended as `output-produced`, or pass an
absolute local `.wav` path. Nothing in the project or file is changed, so both
tools work under the read-only policy.

Results: `integrated_lufs`, `loudness_range_lu`, `max_momentary_lufs`,
`max_short_term_lufs`, `sample_peak_dbfs` and `true_peak_dbtp`. The method is
ITU-R BS.1770 with the EBU Tech 3341/3342 windows and gates. True peak uses 4x
oversampling below 96 kHz, 2x below 192 kHz and none above; `oversampling` states
which. A null means the value does not exist, as for silence or a file shorter
than the window (400 ms for integrated/momentary, 3 s for short-term and range).

A mono file is measured as one channel, about 3 LU lower than the same signal on
two channels. Supported: mono/stereo RIFF or RF64 WAV, PCM 16/24/32 bits or float
32/64 bits, up to 6 hours. MP3, FLAC, surround, truncated files and invalid
samples are refused. Work is split into slices of about 10 ms per timer tick;
it pauses while REAPER renders. One analysis runs at a time.

## Environment

`reaper_get_environment` reports versions, the active project, REAPER resource
location, device sample rate (the native driver's text), and an explicitly
configured project sample rate when present. Query plugins separately with
`reaper_list_available_fx` to avoid returning every installed plugin each time.
`reaper_list_resource_presets` discovers FX-chain and track-template files,
with bounded traversal and no junction/symlink traversal; see the preset tools to
load them. Render-preset enumeration/application is planned;
unsupported data is labelled, never fabricated.
