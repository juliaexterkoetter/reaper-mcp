from pydantic import Field

from reaper_mcp.tools.common import ConfirmParams, Params, Spec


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
        Params,
        "read",
        "Inspect the active project and its session ID.",
    ),
    Spec(
        "reaper_list_projects",
        "project.list",
        Params,
        "read",
        "List open project tabs; IDs are session-scoped.",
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
        "Save the active project to a new .rpp file and keep working on that file. Requires "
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
