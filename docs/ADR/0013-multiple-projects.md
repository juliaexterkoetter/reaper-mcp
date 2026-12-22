# 13: Working in several open projects

## Context
Two MCP sessions may each work on their own tab of one REAPER instance. Until
now only the visible tab was accepted, so changing tabs stopped the other one.

## Decision
Resolve `project_id` to that exact open tab, visible or not. Never fall back to
the visible tab. An ID stands for one tab showing one file: closing the tab or
opening another file in it invalidates the ID. Save As through this tool keeps it.

Use API functions that take a project. Track volume/pan envelope creation and rendering
run a built-in action, which belongs to the visible tab: show the target only for
that call and return to the previous tab. Refuse with ACTIVE_PROJECT_BUSY while
the visible project plays or records, because switching could interrupt it.

Keep the last render and loudness result per project. Only one render and one
analysis run at a time in the whole REAPER process.

## Alternatives
Switching tabs for every operation would disturb the user and playback. Locking a
tab to one client would need session tracking and stale-lock recovery. Several
REAPER processes need separate resource directories and remain planned.

## Consequences
Sessions are separated by the ID each one keeps, not by access control: any
authenticated client can list and address every tab. During a render the visible
tab changes and other sessions receive RENDER_ACTIVE. Two never-saved projects
opened one after the other in the same tab may not be distinguished. Behavior is
fixture-tested; real-host acceptance is outstanding.

Sources: EnumProjects, SelectProjectInstance and InsertTrackInProject in the pinned SDK.
