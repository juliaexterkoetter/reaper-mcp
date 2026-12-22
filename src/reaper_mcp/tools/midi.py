from typing import Self

from pydantic import Field, model_validator

from reaper_mcp.tools.common import Params, ProjectParams, Spec
from reaper_mcp.tools.items import Item

MAX_QUARTER = 1_000_000
VERSION = "midi_version from the latest read of this item"


class Position(ProjectParams):
    position_seconds: float | None = Field(default=None, ge=0, le=8640000)
    position_quarter: float | None = Field(default=None, ge=0, le=MAX_QUARTER)

    @model_validator(mode="after")
    def one_position(self) -> Self:
        if (self.position_seconds is None) == (self.position_quarter is None):
            raise ValueError("Give position_seconds or position_quarter, not both")
        return self


class CreateItem(ProjectParams):
    track: str = Field(min_length=1, max_length=1024, description="Track GUID or unique exact name")
    start_quarter: float = Field(ge=0, le=MAX_QUARTER, description="Absolute quarter note, from 0")
    end_quarter: float = Field(gt=0, le=MAX_QUARTER)
    name: str | None = Field(default=None, min_length=1, max_length=1024)

    @model_validator(mode="after")
    def ordered(self) -> Self:
        if self.end_quarter <= self.start_quarter:
            raise ValueError("end_quarter must be greater than start_quarter")
        return self


class EventList(Item):
    offset: int = Field(default=0, ge=0)
    limit: int = Field(default=200, ge=1, le=1000)


class Note(Params):
    pitch: int = Field(ge=0, le=127, description="MIDI number; 60 is middle C (C4 here)")
    start_quarter: float = Field(ge=0, le=MAX_QUARTER, description="Absolute quarter note")
    length_quarters: float = Field(ge=1 / 256, le=MAX_QUARTER)
    velocity: int = Field(default=96, ge=1, le=127)
    channel: int = Field(default=1, ge=1, le=16)


class AddNotes(Item):
    notes: list[Note] = Field(min_length=1, max_length=1000)


class UpdateNote(Item):
    note_index: int = Field(ge=0)
    expected_midi_version: str = Field(min_length=1, max_length=256, description=VERSION)
    pitch: int | None = Field(default=None, ge=0, le=127)
    velocity: int | None = Field(default=None, ge=1, le=127)
    start_quarter: float | None = Field(default=None, ge=0, le=MAX_QUARTER)
    length_quarters: float | None = Field(default=None, ge=1 / 256, le=MAX_QUARTER)


class DeleteEvents(Item):
    indices: list[int] = Field(min_length=1, max_length=1000)
    expected_midi_version: str = Field(min_length=1, max_length=256, description=VERSION)
    confirm: bool = False


class ControlChange(Params):
    controller: int = Field(ge=0, le=127, description="1 modulation, 11 expression, 64 sustain")
    value: int = Field(ge=0, le=127)
    position_quarter: float = Field(ge=0, le=MAX_QUARTER)
    channel: int = Field(default=1, ge=1, le=16)


class AddControlChanges(Item):
    events: list[ControlChange] = Field(min_length=1, max_length=1000)


SPECS = [
    Spec(
        "reaper_get_musical_position",
        "midi.position",
        Position,
        "read",
        "Convert between seconds and quarter notes; returns tempo, time signature and the "
        "measure's limits. Use it before placing MIDI.",
    ),
    Spec(
        "reaper_create_midi_item",
        "midi.create_item",
        CreateItem,
        "write",
        "Create an empty MIDI item on a track between two absolute quarter-note positions.",
    ),
    Spec(
        "reaper_list_midi_notes",
        "midi.notes",
        EventList,
        "read",
        "List notes of an item's active MIDI take, with the midi_version required for edits.",
    ),
    Spec(
        "reaper_add_midi_notes",
        "midi.add_notes",
        AddNotes,
        "write",
        "Add up to 1000 notes inside an existing MIDI item. All are validated before any is added.",
    ),
    Spec(
        "reaper_update_midi_note",
        "midi.update_note",
        UpdateNote,
        "write",
        "Change pitch, velocity, start or length of one note. Indices change afterwards.",
    ),
    Spec(
        "reaper_delete_midi_notes",
        "midi.delete_notes",
        DeleteEvents,
        "destructive",
        "Delete notes by index after approval. List the notes again before another edit.",
    ),
    Spec(
        "reaper_list_midi_cc",
        "midi.cc",
        EventList,
        "read",
        "List control changes, pitch bend and other channel events of the active MIDI take.",
    ),
    Spec(
        "reaper_add_midi_cc",
        "midi.add_cc",
        AddControlChanges,
        "write",
        "Add control changes such as sustain pedal, modulation or expression to a MIDI item.",
    ),
    Spec(
        "reaper_delete_midi_cc",
        "midi.delete_cc",
        DeleteEvents,
        "destructive",
        "Delete channel events by their index in the CC list, after approval.",
    ),
]
