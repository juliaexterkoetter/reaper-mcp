# 10: Render progress and cancellation

## Context
The render action blocks the main thread, and the official API offers neither a
progress callback nor a cancel function. ADR 3 and the architecture forbid
REAPER API calls from worker threads. The render window has its own Cancel
button, so the host must dispatch window messages while rendering.

## Decision
For the duration of the action only, install a Win32 thread timer. The host's
message loop dispatches it on the main thread, where it serves the bridge.
Dispatch then rejects everything except status and cancel, so no project edit
can happen inside a render.

Report facts: elapsed time and the size read through a file handle. Derive a
percentage only for uncompressed WAV with a known rate, label it an estimate and
never report 100 while the job runs.

Cancel by posting the standard IDCANCEL command to the dialog of this thread that
appeared after the render began. Require exactly one such dialog and require
REAPER to report this project as rendering. Otherwise change nothing. A
requested cancel ends as `cancelled`, and any partial file is kept and reported.

REAPER 7.84 then asks whether to save the incomplete file, and stays blocked until
someone answers. After a cancel requested through the bridge, and only then, press
Yes in the one new dialog that offers Yes and No but no Cancel. Yes keeps the file,
because the bridge deletes no media.

## Alternatives
Worker threads would violate the threading rule or duplicate the bridge.
Synthetic keystrokes could reach another window. Matching window titles would
depend on the language. Killing the process would lose work.

## Consequences
If a REAPER version does not pump messages, status still times out as before. If
its window differs, cancel is refused. Fixture tests reproduce the message loop,
not REAPER's window; the real-host workflow confirms both on REAPER 7.84.

Sources: EnumProjects (index 0x40000000) and RENDER_* in the pinned SDK;
https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-settimer .
