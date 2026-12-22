# Real Windows acceptance test

This test remains necessary: CI does not run REAPER or third-party plugins.
Use a disposable copy of a saved project, with no recording armed. The supplied
`tests/fixtures/acceptance.rpp` has two empty tracks and no media dependencies.
For item/FX/automation/render tests, add a short local audio file and explicitly
choose a plugin and existing envelope available in your installation.

1. Close REAPER, run the release Setup, then open REAPER 7.80+ x64.
2. Open and save a copy of the test project.
3. Open a new terminal and run `reaper-mcp doctor`. All three checks should be OK.
4. Restart Codex. Ask: “Liste todas as tracks do projeto aberto.” Verify actual names.
5. Ask to lower only `Voice` by 3 dB and pan it 10% left. Confirm the readback.
6. Ask to mute/unmute and solo/unsolo `Voice`. Verify the final flags are off.
7. Ask to list its FX. An empty list is correct for this fixture.
8. Ask for Undo after a single volume edit. Approve the destructive Undo request;
   verify the previous volume returns. Do not edit manually between mutation/Undo.
9. Ask to save the existing project, approve, close/reopen it and check values.
10. Close REAPER and run doctor: it should fail with an actionable bridge error.
    Reopen REAPER; doctor should recover without editing configuration.
11. Close REAPER, rerun Setup (idempotent), then uninstall. Verify unrelated files
    and project/media remain. Reinstall for normal use.

Extended acceptance: split/trim an audio item and Undo; inspect takes; add a
plugin discovered by the FX listing and change one normalized parameter; create
and delete a marker/region; edit an existing volume-envelope point and reject a
stale state version. Use returned GUIDs after edits.

Envelope acceptance: on a track without envelopes, create a volume envelope, add a
point and confirm both in REAPER. Repeat the creation and confirm that the point
remains. Create an envelope for one FX parameter. Check that the track selection
did not change and that one Undo reverts each step.

Multiple-project acceptance: open two saved copies in two tabs and connect two client
sessions, one per tab. Edit from both while only one is visible, and confirm that each
edit and its Undo stay in the right project. Create a track in the hidden tab. Render
the hidden tab and confirm that the original tab returns. Repeat while the visible tab
plays and confirm ACTIVE_PROJECT_BUSY. Open another file in one of the tabs and confirm
PROJECT_CHANGED.

MIDI acceptance: in a project with a tempo change, create a MIDI item on a track with
an instrument, add a chord and a sustain pedal, and confirm bar positions and sound in
the MIDI editor. Edit a note by hand and confirm that a deletion based on the earlier
list is refused. Check that one Undo reverts a whole batch.

Instrument acceptance: with a sampler and an instrument loaded, save a REAPER preset, an
FX chain and a track template. Load each one from the client and confirm that the
instrument sounds. Confirm that inserting a template keeps the open project, and record
whether slow instruments cause BRIDGE_TIMEOUT.

Save As acceptance: save a copy under a new name in an existing folder, confirm
the REAPER title bar shows the new file and the original is unchanged. Repeat
with the same destination from another project and confirm it is refused without
`overwrite`. Try an unsaved project, a missing folder and a path with accents.

Rendering is experimental. Configure a simple single master output in REAPER,
approve one render, wait for it to finish, then query render status and compare its job ID. Check the new
output directory, audition the file and confirm original settings were restored.
Render a project long enough to take a minute. While it runs, ask for the status
and confirm that bytes and the estimated percentage grow. Ask to cancel, confirm
the render window closes and the final state is `cancelled`. Record a timeout or
CANCEL_UNAVAILABLE as a limitation of that REAPER version, not as a pass.
A nonempty file is not evidence that rendering completed without cancellation.

Loudness acceptance: after a finished render, ask for its LUFS and true peak and
compare them with REAPER's own render statistics. Analyze a file of several
minutes and confirm that REAPER stays responsive meanwhile.

Optional developer read-only E2E:

```powershell
$env:REAPER_MCP_E2E = "1"
pytest tests/e2e -q
```

To run the disposable real-host checks, start the `Real REAPER` workflow from the
Actions page. They edit, render and replace projects, so never point
`REAPER_MCP_DISPOSABLE_HOST` or `scripts/real_host.py` at a personal installation.

Report the release version, doctor output, and which steps passed. No passwords,
tokens, private audio or complete project files are needed for initial diagnosis.
