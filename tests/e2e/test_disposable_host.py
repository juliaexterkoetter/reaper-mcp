"""Real REAPER checks. They edit, render and replace projects: disposable host only.

Every tool call goes through the MCP server and the native bridge. The `host`
fixture acts as the user and verifies results through ReaScript, not the bridge.
"""

import asyncio
import json
import os
import struct
import subprocess
import sys
import time
from pathlib import Path

import pytest
from mcp.server.mcpserver.exceptions import ToolError

from reaper_mcp.bridge.client import BridgeClient
from reaper_mcp.server import create_server

FOLDER = os.environ.get("REAPER_MCP_DISPOSABLE_HOST", "")
pytestmark = [
    pytest.mark.e2e,
    pytest.mark.skipif(not FOLDER, reason="Requires the disposable REAPER workflow"),
]
SELECT = """
local function tab(name)
  local i = 0
  while true do
    local p, path = reaper.EnumProjects(i)
    if not p then error("no tab " .. name) end
    if path:find(name, 1, true) then return p end
    i = i + 1
  end
end
local first = tab("first")
"""


async def call(tool, **params):
    server = create_server(BridgeClient(Path(FOLDER)))
    result = await server.call_tool(tool, {"params": params})
    return json.loads(result.content[0].text)["result"]


async def fails(code, tool, **params):
    with pytest.raises(ToolError, match=code):
        await call(tool, **params)


@pytest.fixture(scope="module")
def host():
    folder = Path(FOLDER) / "driver"

    def run(code):
        response = folder / "response.txt"
        response.unlink(missing_ok=True)
        (folder / "request.tmp").write_text(code, encoding="utf-8")
        (folder / "request.tmp").replace(folder / "request.lua")
        limit = time.monotonic() + 20
        while not response.exists():
            assert time.monotonic() < limit, "The test script inside REAPER did not answer"
            time.sleep(0.05)
        status, value = response.read_text(encoding="utf-8").split("\n", 1)
        assert status == "ok", value
        return value

    second = (Path(FOLDER) / "projects" / "second.rpp").as_posix()
    run(
        "reaper.Main_OnCommand(41929, 0)\n"  # New project tab, ignoring the default template
        f'reaper.Main_openProject("noprompt:{second}")\n'
        + SELECT
        + "reaper.SelectProjectInstance(first)"
    )
    return run


@pytest.fixture
async def tabs(host):
    """IDs of the visible first project and the hidden second one."""
    host(SELECT + "reaper.OnStopButton() reaper.SelectProjectInstance(first)")
    ids = {Path(p["path"]).stem: p for p in await call("reaper_list_projects")}
    assert ids["first"]["active"] and not ids["second"]["active"]
    return ids["first"]["project_id"], ids["second"]["project_id"]


async def new_track(project, name):
    return (await call("reaper_create_track", project_id=project, name=name))["guid"]


def show_windows():
    script = Path(__file__).parents[2] / "scripts" / "real_host.py"
    done = subprocess.run([sys.executable, str(script), "windows", FOLDER], capture_output=True)
    print(done.stdout.decode(errors="replace"))


def visible(host):
    return Path(host("local _, path = reaper.EnumProjects(-1) return path").replace("\\", "/")).stem


def note(start, length, pitch, **extra):
    return {"start_quarter": start, "length_quarters": length, "pitch": pitch, **extra}


async def finished(tool, project, seconds=60):
    limit = time.monotonic() + seconds
    while time.monotonic() < limit:
        try:
            status = await call(tool, project_id=project)
        except ToolError as error:
            assert "BRIDGE_TIMEOUT" in str(error)
            continue
        if status["state"] not in ("queued", "running"):
            return status
        await asyncio.sleep(0.2)
    raise AssertionError("The job did not finish")


async def test_edits_stay_in_the_hidden_project(host, tabs):
    first, second = tabs
    before = host(SELECT + "return reaper.CountTracks(first)")
    track = await new_track(second, "Hidden")
    await call("reaper_set_track_volume", project_id=second, track=track, volume_db=-6.0)
    assert visible(host) == "first"
    assert host(SELECT + "return reaper.CountTracks(first)") == before
    assert float(
        host(
            SELECT + 'local p = tab("second")\n'
            "return reaper.GetMediaTrackInfo_Value("
            'reaper.GetTrack(p, reaper.CountTracks(p) - 1), "D_VOL")'
        )
    ) == pytest.approx(10 ** (-6 / 20))
    await fails("TRACK_NOT_FOUND", "reaper_get_track", project_id=first, track=track)
    # Undo in one project must not touch the other one.
    other = await new_track(first, "Visible")
    await call("reaper_undo", project_id=second, confirm=True)
    restored = await call("reaper_get_track", project_id=second, track=track)
    assert restored["volume_db"] == pytest.approx(0)
    await call("reaper_get_track", project_id=first, track=other)


async def test_id_survives_the_user_changing_tabs(host, tabs):
    first, _ = tabs
    host(SELECT + 'reaper.SelectProjectInstance(tab("second"))')
    assert visible(host) == "second"
    assert (await call("reaper_get_project", project_id=first))["path"].endswith("first.rpp")


async def test_envelope_in_hidden_project_restores_the_tab(host, tabs):
    _, second = tabs
    track = await new_track(second, "Envelope")
    created = await call(
        "reaper_create_track_envelope", project_id=second, track=track, kind="volume"
    )
    print("Envelope:", created)
    assert created["active"] and created["visible"] and visible(host) == "first"
    assert created["created"] or created["activated"]
    await call(
        "reaper_create_automation_point",
        project_id=second,
        track=track,
        envelope=created["guid"],
        time_seconds=2.0,
        value=-12.0,
        unit="db",
    )
    again = await call(
        "reaper_create_track_envelope", project_id=second, track=track, kind="volume"
    )
    assert not again["created"] and again["point_count"] == created["point_count"] + 1


async def test_playback_is_not_interrupted(host, tabs):
    first, second = tabs
    track = "Keys"  # From the project file, without default envelopes
    await call("reaper_play", project_id=first)
    await asyncio.sleep(0.5)
    if host("return reaper.GetPlayState()") != "1":
        pytest.skip("This machine cannot play audio")
    await fails(
        "ACTIVE_PROJECT_BUSY",
        "reaper_create_track_envelope",
        project_id=second,
        track=track,
        kind="pan",
    )
    assert host("return reaper.GetPlayState()") == "1" and visible(host) == "first"
    await call("reaper_stop", project_id=first)


async def test_midi_round_trip(host, tabs):
    _, second = tabs
    place = await call("reaper_get_musical_position", project_id=second, position_quarter=6.0)
    assert place["position_seconds"] == pytest.approx(4.0)  # 90 BPM, unlike the visible 120
    assert place["measure_start_quarter"] == pytest.approx(4) and place["tempo_bpm"] == 90
    bar = await call("reaper_get_musical_position", project_id=second, position_quarter=4.0)
    assert bar["measure"] == place["measure"] == 2

    track = await new_track(second, "MIDI")
    item = await call(
        "reaper_create_midi_item",
        project_id=second,
        track=track,
        start_quarter=4.0,
        end_quarter=12.0,
        name="Violão",
    )
    assert item["position_seconds"] == pytest.approx(4 / 1.5) and item["take"]["name"] == "Violão"
    target = {"project_id": second, "item": item["guid"]}
    await call(
        "reaper_add_midi_notes",
        **target,
        notes=[note(8.0, 4.0, 67, channel=2), note(4.0, 1.0, 60), note(4.5, 0.25, 64)],
    )
    listed = await call("reaper_list_midi_notes", **target)
    assert [n["pitch"] for n in listed["notes"]] == [60, 64, 67]
    print("Notes:", listed)
    print(
        host(
            SELECT + 'local p = tab("second")\n'
            "local item = reaper.GetMediaItem(p, reaper.CountMediaItems(p) - 1)\n"
            "local take = reaper.GetActiveTake(item)\n"
            'local out = {reaper.GetMediaItemInfo_Value(item, "D_POSITION")}\n'
            "for _, q in ipairs({4, 4.5, 8, 12}) do\n"
            "  out[#out + 1] = q .. '>' .. reaper.MIDI_GetPPQPosFromProjQN(take, q)\nend\n"
            "for i = 0, 2 do\n"
            "  local _, _, _, a, b, _, n = reaper.MIDI_GetNote(take, i)\n"
            "  out[#out + 1] = n .. ':' .. a .. '-' .. b\nend\n"
            "for _, t in ipairs({0, 480, 3840}) do\n"
            "  out[#out + 1] = t .. '<' .. reaper.MIDI_GetProjQNFromPPQPos(take, t)\nend\n"
            "return table.concat(out, ' ')"
        )
    )
    assert [n["start_quarter"] for n in listed["notes"]] == pytest.approx([4, 4.5, 8])
    assert [n["length_quarters"] for n in listed["notes"]] == pytest.approx([1, 0.25, 4])
    assert listed["notes"][2]["channel"] == 2
    await fails("OUTSIDE_ITEM", "reaper_add_midi_notes", **target, notes=[note(11.5, 1.0, 60)])

    # The user edits by hand after the list was read.
    host(
        SELECT + 'local p = tab("second")\n'
        "local item = reaper.GetMediaItem(p, reaper.CountMediaItems(p) - 1)\n"
        "reaper.MIDI_InsertNote(reaper.GetActiveTake(item), false, false, 0, 100, 0, 50, 90)"
    )
    stale = {"expected_midi_version": listed["midi_version"]}
    await fails(
        "MIDI_CHANGED", "reaper_delete_midi_notes", **target, **stale, indices=[0], confirm=True
    )
    fresh = await call("reaper_list_midi_notes", **target)
    assert fresh["total"] == 4
    index = next(n["index"] for n in fresh["notes"] if n["pitch"] == 50)
    after = await call(
        "reaper_delete_midi_notes",
        **target,
        indices=[index],
        expected_midi_version=fresh["midi_version"],
        confirm=True,
    )
    assert after["note_count"] == 3
    await call("reaper_undo", project_id=second, confirm=True)
    fresh = await call("reaper_list_midi_notes", **target)
    assert fresh["total"] == 4, "One Undo must restore the deleted note"
    await call(
        "reaper_update_midi_note",
        **target,
        note_index=next(n["index"] for n in fresh["notes"] if n["pitch"] == 64),
        expected_midi_version=fresh["midi_version"],
        pitch=65,
        start_quarter=6.0,
    )
    moved = await call("reaper_list_midi_notes", **target)
    changed = next(n for n in moved["notes"] if n["pitch"] == 65)
    assert changed["start_quarter"] == pytest.approx(6)
    assert changed["length_quarters"] == pytest.approx(0.25)

    await call(
        "reaper_add_midi_cc",
        **target,
        events=[
            {"controller": 64, "value": 127, "position_quarter": 4.0},
            {"controller": 64, "value": 0, "position_quarter": 8.0},
        ],
    )
    pedal = await call("reaper_list_midi_cc", **target)
    assert [e["value"] for e in pedal["events"]] == [127, 0]
    assert pedal["events"][1]["position_quarter"] == pytest.approx(8)


async def test_batch_of_notes_is_one_undo(tabs):
    first, _ = tabs
    track = await new_track(first, "Batch")
    item = await call(
        "reaper_create_midi_item",
        project_id=first,
        track=track,
        start_quarter=0.0,
        end_quarter=64.0,
    )
    target = {"project_id": first, "item": item["guid"]}
    notes = [note(i / 16, 1 / 16, 40 + i % 40) for i in range(1000)]
    assert (await call("reaper_add_midi_notes", **target, notes=notes))["added"] == 1000
    await call("reaper_undo", project_id=first, confirm=True)
    assert (await call("reaper_list_midi_notes", **target))["total"] == 0


async def test_presets_chain_and_template(host, tabs):
    first, second = tabs
    track = await new_track(second, "Synth")
    fx = await call(
        "reaper_add_fx", project_id=second, track=track, plugin="VSTi: ReaSynth (Cockos)"
    )
    target = {"project_id": second, "track": track, "fx": fx["guid"]}
    await call("reaper_set_fx_parameter", **target, parameter=0, normalized_value=0.25)
    host(
        SELECT + 'local p = tab("second")\n'
        "local t = reaper.GetTrack(p, reaper.CountTracks(p) - 1)\n"
        'local _, chunk = reaper.GetTrackStateChunk(t, "", false)\n'
        "local function save(path, text)\n"
        '  local f = io.open(reaper.GetResourcePath() .. path, "wb") f:write(text) f:close()\n'
        "end\n"
        'save("/TrackTemplates/Synth.RTrackTemplate", chunk)\n'
        'local from = chunk:find("BYPASS", 1, true)\n'
        'local to = select(2, chunk:find("\\nWAK [^\\n]*\\n", from))\n'
        'save("/FXChains/Synth.RfxChain", chunk:sub(from, to))'
    )
    files = await call("reaper_list_resource_presets")
    assert files["fx_chains"]["files"] == ["Synth.RfxChain"]
    assert files["track_templates"]["files"] == ["Synth.RTrackTemplate"]

    other = await new_track(second, "Chain")
    added = await call(
        "reaper_add_fx_chain", project_id=second, track=other, chain="Synth.RfxChain"
    )
    assert len(added["added"]) == 1 and "ReaSynth" in added["added"][0]["name"]
    value = await call(
        "reaper_get_fx_parameter",
        project_id=second,
        track=other,
        fx=added["added"][0]["guid"],
        parameter=0,
    )
    assert value["normalized_value"] == pytest.approx(0.25, abs=0.01), "The chain lost its state"

    visible_tracks = len(await call("reaper_list_tracks", project_id=first))
    inserted = await call(
        "reaper_insert_track_template", project_id=second, template="Synth.RTrackTemplate"
    )
    assert len(inserted["tracks"]) == 1 and "ReaSynth" in inserted["tracks"][0]["fx"][0]["name"]
    assert visible(host) == "first"
    assert len(await call("reaper_list_tracks", project_id=first)) == visible_tracks
    assert (await call("reaper_get_project", project_id=second))["path"].endswith("second.rpp")

    plugins = await call("reaper_list_available_fx", query="ReaEQ")
    eq = await call(
        "reaper_add_fx",
        project_id=second,
        track=track,
        plugin=plugins["plugins"][0]["identifier"],
    )
    target["fx"] = eq["guid"]
    presets = await call("reaper_list_fx_presets", **target)
    print("ReaEQ presets:", presets)
    assert presets["current"]["total"] > 0
    chosen = await call("reaper_set_fx_preset", **target, index=0)
    assert chosen["preset"]["index"] == 0 and chosen["preset"]["name"]
    named = await call("reaper_set_fx_preset", **target, name=chosen["preset"]["name"])
    assert named["preset"]["index"] == 0
    await fails("PRESET_NOT_FOUND", "reaper_set_fx_preset", **target, name="does not exist")


WAV_16 = 'reaper.GetSetProjectInfo_String(p, "RENDER_FORMAT", "ZXZhdxAAAQ==", true)\n'


async def test_render_hidden_project_and_measure_it(host, tabs):
    first, second = tabs
    host(SELECT + 'local p = tab("second")\n' + WAV_16)
    job = await call("reaper_render_project", project_id=second, confirm=True)
    status = await finished("reaper_get_render_status", second)
    print("Render:", status)
    assert status["state"] == "output-produced" and status["job_id"] == job["job_id"]
    assert visible(host) == "first"
    assert (await call("reaper_get_render_status", project_id=first))["state"] == "idle"
    data = Path(status["target"]).read_bytes()
    assert data[:4] in (b"RIFF", b"RF64") and struct.unpack_from("<H", data, 22)[0] == 2

    await fails("NO_RENDER_OUTPUT", "reaper_analyze_loudness", project_id=first)
    await call("reaper_analyze_loudness", project_id=second)
    result = await finished("reaper_get_loudness_analysis", second)
    print("Loudness:", result)
    assert result["state"] == "completed"


async def test_cancel_a_long_render(host, tabs):
    first, _ = tabs
    host(
        SELECT
        + "local p = first\n"
        + WAV_16
        + 'reaper.GetSetProjectInfo(p, "RENDER_BOUNDSFLAG", 0, true)\n'
        'reaper.GetSetProjectInfo(p, "RENDER_STARTPOS", 0, true)\n'
        'reaper.GetSetProjectInfo(p, "RENDER_ENDPOS", 20000, true)'
    )
    job = await call("reaper_render_project", project_id=first, confirm=True)
    limit = time.monotonic() + 30
    while (status := await call("reaper_get_render_status", project_id=first))["state"] == "queued":
        assert time.monotonic() < limit
        await asyncio.sleep(0.05)
    print("While rendering:", status)
    assert status["state"] == "running"
    await fails("RENDER_ACTIVE", "reaper_list_tracks", project_id=first)
    await call("reaper_cancel_render", project_id=first, job_id=job["job_id"])
    show_windows()
    await asyncio.sleep(2)
    show_windows()
    status = await finished("reaper_get_render_status", first, seconds=20)
    print("After cancel:", status)
    assert status["state"] == "cancelled"


async def test_save_as_keeps_the_id_and_replacing_the_file_ends_it(host, tabs):
    _, second = tabs
    folder = Path(FOLDER) / "projects"
    path = folder / "second cópia.rpp"
    await call("reaper_save_project_as", project_id=second, path=str(path), confirm=True)
    assert path.read_bytes().startswith(b"<REAPER_PROJECT ")
    assert (await call("reaper_get_project", project_id=second))["path"].endswith(path.name)
    third = (folder / "third.rpp").as_posix()
    host(
        SELECT + 'reaper.SelectProjectInstance(tab("second"))\n'
        f'reaper.Main_openProject("noprompt:{third}")\nreaper.SelectProjectInstance(first)'
    )
    await fails("PROJECT_CHANGED", "reaper_list_tracks", project_id=second)
    replaced = {Path(p["path"]).stem: p for p in await call("reaper_list_projects")}["third"]
    tracks = await call("reaper_list_tracks", project_id=replaced["project_id"])
    assert [t["name"] for t in tracks] == ["X"]
