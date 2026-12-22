# 9: Save As path and overwrite policy

## Context
A Save As can silently destroy another project. The host function
Main_SaveProjectEx returns no status and does not ask before overwriting.

## Decision
Accept only an absolute local `.rpp` path in an existing directory. Resolve the
directory before checking it, so links cannot redirect output to a network
drive. Refuse streams, device names, non-regular files and any file belonging to
an open tab. Refuse existing files unless `overwrite` is passed in addition to
the normal destructive confirmation. Verify the project header, the write time
of an overwritten file and the project's resulting path before reporting success.

## Alternatives
The native dialog would block the bridge. Creating directories or copying media
would hide side effects. Writing to a temporary name and renaming would leave
REAPER attached to the wrong file.

## Consequences
The existence check and the host write are not atomic; same-user processes are
trusted, as in ADR 6. Saving is not part of Undo. Host behavior is covered by
substituted SDK functions only until acceptance is recorded in VALIDATION.md.

Source: Main_SaveProjectEx in the pinned SDK and
https://www.reaper.fm/sdk/reascript/reascripthelp.html .
