import pytest
from mcp.server.mcpserver.exceptions import ToolError

from reaper_mcp.server import create_server


class RecordingBridge:
    def __init__(self):
        self.calls = []

    async def call(self, method, params=None):
        self.calls.append((method, params))
        return {"method": method}


async def test_tools_have_typed_schemas():
    tools = {t.name: t for t in await create_server().list_tools()}
    assert tools["reaper_get_project"].annotations.read_only_hint
    assert tools["reaper_save_project"].annotations.destructive_hint
    assert "params" in tools["reaper_save_project"].input_schema["properties"]


async def test_read_only_prevents_bridge_call():
    bridge = RecordingBridge()
    server = create_server(bridge, "read-only")
    with pytest.raises(ToolError, match="PERMISSION_DENIED"):
        await server.call_tool(
            "reaper_save_project", {"params": {"project_id": "1", "confirm": True}}
        )
    assert not bridge.calls


async def test_confirmation_and_schema():
    bridge = RecordingBridge()
    server = create_server(bridge)
    with pytest.raises(ToolError, match="CONFIRMATION_REQUIRED"):
        await server.call_tool("reaper_save_project", {"params": {"project_id": "1"}})
    assert not bridge.calls
    await server.call_tool("reaper_save_project", {"params": {"project_id": "1", "confirm": True}})
    assert bridge.calls[0][0] == "project.save"


@pytest.mark.parametrize(
    "params",
    [
        {"project_id": "1", "track": "Voz", "volume_db": 25.0},
        {"project_id": "1", "track": "Voz", "volume_db": float("nan")},
        {"project_id": "1", "track": "Voz", "volume_db": "-3"},
        {"project_id": "1", "track": "Voz", "volume_db": -3.0, "unknown": 1},
    ],
)
async def test_track_validation(params):
    bridge = RecordingBridge()
    with pytest.raises(ToolError):
        await create_server(bridge).call_tool("reaper_set_track_volume", {"params": params})
    assert not bridge.calls


async def test_relative_volume_forwarded():
    bridge = RecordingBridge()
    await create_server(bridge).call_tool(
        "reaper_set_track_volume",
        {"params": {"project_id": "1", "track": "Voz", "volume_db": -3.0, "relative": True}},
    )
    assert bridge.calls[0][1]["relative"] is True


async def test_item_trim_requires_approval():
    bridge = RecordingBridge()
    with pytest.raises(ToolError, match="CONFIRMATION_REQUIRED"):
        await create_server(bridge).call_tool(
            "reaper_trim_item",
            {
                "params": {
                    "project_id": "1",
                    "item": "{A}",
                    "start_seconds": 5.0,
                    "end_seconds": 10.0,
                }
            },
        )
    assert not bridge.calls


async def test_save_as_defaults_to_no_overwrite():
    bridge = RecordingBridge()
    params = {"project_id": "1", "path": "C:/Músicas/Cópia.RPP", "confirm": True}
    await create_server(bridge).call_tool("reaper_save_project_as", {"params": params})
    assert bridge.calls == [("project.save_as", {**params, "overwrite": False})]


@pytest.mark.parametrize("path", ["C:/music/song.wav", "C:/music/song", "", ".rpp"])
async def test_save_as_rejects_non_project_paths(path):
    bridge = RecordingBridge()
    with pytest.raises(ToolError):
        await create_server(bridge).call_tool(
            "reaper_save_project_as",
            {"params": {"project_id": "1", "path": path, "confirm": True}},
        )
    assert not bridge.calls


async def test_unknown_envelope_kind_is_rejected():
    bridge = RecordingBridge()
    with pytest.raises(ToolError):
        await create_server(bridge).call_tool(
            "reaper_create_track_envelope",
            {"params": {"project_id": "1", "track": "Voz", "kind": "tempo"}},
        )
    assert not bridge.calls


NOTE = {"pitch": 60, "start_quarter": 0.0, "length_quarters": 1.0}


@pytest.mark.parametrize(
    "notes",
    [
        [],
        [NOTE] * 1001,
        [{**NOTE, "pitch": 128}],
        [{**NOTE, "velocity": 0}],
        [{**NOTE, "channel": 17}],
        [{**NOTE, "length_quarters": 0.0}],
        [{**NOTE, "unknown": 1}],
    ],
)
async def test_invalid_midi_notes_are_rejected(notes):
    bridge = RecordingBridge()
    with pytest.raises(ToolError):
        await create_server(bridge).call_tool(
            "reaper_add_midi_notes",
            {"params": {"project_id": "1", "item": "{A}", "notes": notes}},
        )
    assert not bridge.calls


async def test_midi_note_defaults_are_forwarded():
    bridge = RecordingBridge()
    await create_server(bridge).call_tool(
        "reaper_add_midi_notes",
        {"params": {"project_id": "1", "item": "{A}", "notes": [NOTE]}},
    )
    assert bridge.calls[0][1]["notes"] == [{**NOTE, "velocity": 96, "channel": 1}]


@pytest.mark.parametrize("extra", [{}, {"position_seconds": 1.0, "position_quarter": 1.0}])
async def test_musical_position_needs_exactly_one_unit(extra):
    bridge = RecordingBridge()
    with pytest.raises(ToolError):
        await create_server(bridge).call_tool(
            "reaper_get_musical_position", {"params": {"project_id": "1", **extra}}
        )
    assert not bridge.calls


@pytest.mark.parametrize("template", ["C:/song.rpp", "piano.RfxChain", ""])
async def test_only_track_templates_can_be_inserted(template):
    bridge = RecordingBridge()
    with pytest.raises(ToolError):
        await create_server(bridge).call_tool(
            "reaper_insert_track_template",
            {"params": {"project_id": "1", "template": template}},
        )
    assert not bridge.calls
