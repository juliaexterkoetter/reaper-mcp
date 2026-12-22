from test_disposable_host import SELECT, call, host, new_track, note, pytestmark, tabs  # noqa: F401

LUA = r"""
local out = {}
local p = tab("second")
local function show(name, item)
  local take = reaper.GetActiveTake(item)
  out[#out + 1] = string.format("%s pos=%.4f len=%.4f ppq0=%.4f ppq960=%.4f ppq(q4)=%.2f", name,
    reaper.GetMediaItemInfo_Value(item, "D_POSITION"), reaper.GetMediaItemInfo_Value(item, "D_LENGTH"),
    reaper.MIDI_GetProjQNFromPPQPos(take, 0), reaper.MIDI_GetProjQNFromPPQPos(take, 960),
    reaper.MIDI_GetPPQPosFromProjQN(take, 4))
end
local t = reaper.GetTrack(p, 0)
local a = reaper.CreateNewMIDIItemInProj(t, 4 / 1.5, 12 / 1.5, false)
show("hidden/sec seen hidden", a)
local b = reaper.CreateNewMIDIItemInProj(t, 4, 12, true)
show("hidden/qn seen hidden", b)
reaper.SelectProjectInstance(p)
show("hidden/sec seen visible", a)
show("hidden/qn seen visible", b)
local c = reaper.CreateNewMIDIItemInProj(t, 4 / 1.5, 12 / 1.5, false)
show("visible/sec seen visible", c)
reaper.SelectProjectInstance(first)
show("visible/sec seen hidden", c)
for _, i in ipairs({a, b, c}) do reaper.DeleteTrackMediaItem(t, i) end
return table.concat(out, "\n")
"""
STATE = """
local p = %s
local out = {tostring(reaper.Undo_CanUndo2(p)), "items " .. reaper.CountMediaItems(p)}
for i = 0, reaper.CountMediaItems(p) - 1 do
  local it = reaper.GetMediaItem(p, i)
  local _, g = reaper.GetSetMediaItemInfo_String(it, "GUID", "", false)
  local _, n = reaper.MIDI_CountEvts(reaper.GetActiveTake(it))
  out[#out + 1] = g .. "=" .. n
end
return table.concat(out, " | ")
"""


async def test_probe(host, tabs):  # noqa: F811
    print("\n" + host(SELECT + LUA))
    for project, where in ((tabs[0], "first"), (tabs[1], 'tab("second")')):
        track = await new_track(project, "P")
        print("track:", host(SELECT + STATE % where))
        item = await call(
            "reaper_create_midi_item",
            project_id=project, track=track, start_quarter=0.0, end_quarter=64.0,
        )
        print("item:", host(SELECT + STATE % where))
        target = {"project_id": project, "item": item["guid"]}
        for q in (8.0, 10.0):
            await call("reaper_add_midi_notes", **target, notes=[note(q, 1.0, 60)])
            print("note:", host(SELECT + STATE % where))
        for _ in range(3):
            await call("reaper_undo", project_id=project, confirm=True)
            print("undo:", host(SELECT + STATE % where))
