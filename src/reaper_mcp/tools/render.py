from pydantic import Field

from reaper_mcp.tools.common import ConfirmParams, ProjectParams, Spec


class Settings(ProjectParams):
    sample_rate: int = Field(ge=8000, le=384000)
    channels: int = Field(ge=1, le=64)


class Render(ConfirmParams):
    output_directory: str | None = Field(default=None, max_length=32700)


class Cancel(ProjectParams):
    job_id: str = Field(min_length=1, max_length=256, description="From render start or status")


SPECS = [
    Spec(
        "reaper_get_render_settings",
        "render.settings",
        ProjectParams,
        "read",
        "Read current render settings. Rendering supports single master-mix output only.",
    ),
    Spec(
        "reaper_set_render_settings",
        "render.set_settings",
        Settings,
        "write",
        "Set render sample rate and channel count, preserving other settings.",
    ),
    Spec(
        "reaper_render_project",
        "render.start",
        Render,
        "render",
        "Queue a render in a new directory after approval. Inspect status later.",
    ),
    Spec(
        "reaper_get_render_status",
        "render.status",
        ProjectParams,
        "read",
        "Inspect the last render job, with elapsed time, bytes written and an estimated percentage "
        "while it runs. Reads may still time out while REAPER is busy; retry later.",
    ),
    Spec(
        "reaper_cancel_render",
        "render.cancel",
        Cancel,
        "write",
        "Ask REAPER to cancel the current render job. Read the status afterwards; a partial file "
        "may remain and is never deleted.",
    ),
]
