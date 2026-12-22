from pydantic import Field

from reaper_mcp.tools.common import ConfirmParams, Params, Spec


class Inspect(Params):
    project_id: str | None = Field(
        default=None,
        min_length=1,
        max_length=128,
        description="Project to inspect; omit for the visible one",
    )


class SaveAs(ConfirmParams):
    path: str = Field(
        min_length=5,
        max_length=32700,
        pattern=r"(?i)\.rpp$",
        description="Absolute local .rpp path; its directory must already exist",
    )
    overwrite: bool = Field(
        default=False, description="Replace an existing file, only after explicit user approval"
    )


SPECS = [
    Spec(
        "reaper_get_project",
        "project.get",
        Inspect,
        "read",
        "Inspect the visible project, or the open project with the given session ID.",
    ),
    Spec(
        "reaper_list_projects",
        "project.list",
        Params,
        "read",
        "List open project tabs. Every tool works on the tab whose project_id it receives, visible "
        "or not; keep using the ID of your own project.",
    ),
    Spec(
        "reaper_save_project",
        "project.save",
        ConfirmParams,
        "destructive",
        "Save the existing project file. Requires confirmation; unsaved projects are rejected.",
    ),
    Spec(
        "reaper_save_project_as",
        "project.save_as",
        SaveAs,
        "destructive",
        "Save the project to a new .rpp file and keep working on that file. Requires "
        "confirmation; existing files are refused unless overwrite=true. Media is not copied.",
    ),
    Spec(
        "reaper_undo",
        "project.undo",
        ConfirmParams,
        "destructive",
        "Undo the last native REAPER edit, which may be a manual edit.",
    ),
    Spec(
        "reaper_redo",
        "project.redo",
        ConfirmParams,
        "destructive",
        "Redo the last native REAPER edit.",
    ),
]
