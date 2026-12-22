from typing import Self

from pydantic import Field, model_validator

from reaper_mcp.tools.common import ProjectParams, Spec

RELATIVE = "Relative name exactly as listed by reaper_list_resource_presets"


class Fx(ProjectParams):
    track: str = Field(min_length=1, max_length=1024, description="Track GUID or unique exact name")
    fx: str = Field(min_length=1, max_length=128, description="FX instance GUID")


class SetPreset(Fx):
    name: str | None = Field(default=None, min_length=1, max_length=1024)
    index: int | None = Field(default=None, ge=0)

    @model_validator(mode="after")
    def one_selector(self) -> Self:
        if (self.name is None) == (self.index is None):
            raise ValueError("Give a preset name or an index, not both")
        return self


class AddChain(ProjectParams):
    track: str = Field(min_length=1, max_length=1024)
    chain: str = Field(
        min_length=1, max_length=4096, pattern=r"(?i)\.rfxchain$", description=RELATIVE
    )


class InsertTemplate(ProjectParams):
    template: str = Field(
        min_length=1, max_length=4096, pattern=r"(?i)\.rtracktemplate$", description=RELATIVE
    )


SPECS = [
    Spec(
        "reaper_list_fx_presets",
        "fx.presets",
        Fx,
        "read",
        "Show an FX's current preset, the total REAPER can select and its saved user presets.",
    ),
    Spec(
        "reaper_set_fx_preset",
        "fx.set_preset",
        SetPreset,
        "write",
        "Load a preset by exact name or index, for example a sampler saved with its instrument. "
        "Replaces the FX's current settings; Undo restores them.",
    ),
    Spec(
        "reaper_add_fx_chain",
        "fx.add_chain",
        AddChain,
        "write",
        "Add a saved FX chain, including any instrument inside it, to the end of a track's FX. "
        "After a timeout list the FX before anything else; samplers can load slowly.",
    ),
    Spec(
        "reaper_insert_track_template",
        "tracks.insert_template",
        InsertTemplate,
        "write",
        "Insert the tracks of a saved track template, with their FX and loaded instruments. "
        "After a timeout list the tracks before anything else; samplers can load slowly.",
    ),
]
