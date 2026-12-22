from pydantic import Field

from reaper_mcp.tools.common import ProjectParams, Spec


class Analyze(ProjectParams):
    path: str | None = Field(
        default=None,
        min_length=5,
        max_length=32700,
        description="Absolute local WAV path; omit to analyze the last finished render",
    )


SPECS = [
    Spec(
        "reaper_analyze_loudness",
        "analysis.start",
        Analyze,
        "read",
        "Start measuring LUFS, loudness range, sample peak and true peak of a mono/stereo WAV. "
        "Changes nothing; read the result with reaper_get_loudness_analysis.",
    ),
    Spec(
        "reaper_get_loudness_analysis",
        "analysis.status",
        ProjectParams,
        "read",
        "Read progress or measurements of the last loudness analysis. Null means not measurable.",
    ),
]
