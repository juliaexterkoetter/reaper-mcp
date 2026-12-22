#pragma once
#include "api.hpp"
#include "bridge.hpp"
#include "paths.hpp"
#include <map>
#include <set>
#include <cmath>

namespace rmcp {
inline std::string text(const json& p, const char* key, size_t maximum = 4096) {
    if (!p.contains(key) || !p.at(key).is_string()) throw Error("INVALID_PARAMETER", std::string(key)+" must be text");
    auto value = p.at(key).get<std::string>();
    if (value.empty() || value.size() > maximum || value.find('\0') != std::string::npos)
        throw Error("INVALID_PARAMETER", std::string(key)+" has invalid length or NUL");
    return value;
}
inline double number(const json& p, const char* key, double low, double high) {
    if (!p.contains(key) || !p.at(key).is_number()) throw Error("INVALID_PARAMETER", std::string(key)+" must be a number");
    double value = p.at(key).get<double>();
    if (!std::isfinite(value) || value < low || value > high) throw Error("INVALID_PARAMETER", std::string(key)+" out of range");
    return value;
}
inline int integer(const json& p, const char* key, int low, int high) {
    if (!p.contains(key) || !p.at(key).is_number_integer()) throw Error("INVALID_PARAMETER", std::string(key)+" must be an integer");
    return static_cast<int>(number(p,key,low,high));
}
inline std::map<ReaProject*,std::string> project_ids;
inline std::map<ReaProject*,std::string> project_files;
inline unsigned long long next_project = 0;
inline std::string new_project_id() {
    return std::to_string(GetCurrentProcessId())+"-"+std::to_string(++next_project);
}
// REAPER reuses a tab (and possibly its address) for another file. An ID therefore
// stands for one tab showing one file: when the file changes, the old ID dies.
inline void refresh_projects() {
    std::set<ReaProject*> live;
    char path[32768];
    for (int i=0;; ++i) {
        path[0]=0;
        auto* p=EnumProjects(i,path,sizeof(path));
        if (!p) break;
        live.insert(p);
        if (!project_ids.count(p) || project_files[p]!=path) {
            project_ids[p]=new_project_id();
            project_files[p]=path;
        }
    }
    for (auto it=project_ids.begin();it!=project_ids.end();)
        if (!live.count(it->first)) { project_files.erase(it->first); it=project_ids.erase(it); } else ++it;
}
// Resolves the exact tab named by the caller, whether or not it is the visible one.
inline ReaProject* project(const json& p) {
    refresh_projects();
    const auto id=text(p,"project_id",128);
    for (const auto& entry:project_ids) if (entry.second==id) return entry.first;
    throw Error("PROJECT_CHANGED", "That project was closed or replaced; list projects and inspect again");
}
inline std::filesystem::path project_path(ReaProject* proj) {
    char path[32768]{};
    for (int i=0;auto* p=EnumProjects(i,path,sizeof(path));++i) {
        if (p==proj) return std::filesystem::u8path(path);
        path[0]=0;
    }
    return {};
}
inline json project_info(ReaProject* proj) {
    char name[4096]{};
    GetProjectName(proj,name,sizeof(name));
    return {{"project_id",project_ids.at(proj)},{"name",name},{"path",project_path(proj).u8string()},
        {"active",EnumProjects(-1,nullptr,0)==proj},
        {"track_count",CountTracks(proj)},{"state_version",GetProjectStateChangeCount(proj)},
        {"dirty",IsProjectDirty(proj)!=0}};
}
// A few operations run a built-in REAPER action, which belongs to the visible tab.
// Show the target only for that call, then return to the tab the user was viewing.
class VisibleProject {
    ReaProject* previous=nullptr;
public:
    explicit VisibleProject(ReaProject* target) {
        auto* current=EnumProjects(-1,nullptr,0);
        if (!current || current==target) return;
        if (GetPlayStateEx(current)!=0)
            throw Error("ACTIVE_PROJECT_BUSY", "The visible project is playing or recording; stop it first");
        SelectProjectInstance(target);
        if (EnumProjects(-1,nullptr,0)!=target) {
            SelectProjectInstance(current);
            throw Error("PROJECT_SWITCH_FAILED", "REAPER did not show the requested project");
        }
        previous=current;
    }
    ~VisibleProject() {
        if (!previous) return;
        for (int i=0;auto* p=EnumProjects(i,nullptr,0);++i) if (p==previous) { SelectProjectInstance(previous); return; }
    }
    VisibleProject(const VisibleProject&)=delete;
    VisibleProject& operator=(const VisibleProject&)=delete;
};
inline json save_project_as(const json& p) {
    auto* proj=project(p);
    if(p.contains("overwrite") && !p.at("overwrite").is_boolean())
        throw Error("INVALID_PARAMETER","overwrite must be a boolean");
    const bool overwrite=p.value("overwrite",false);
    auto target=std::filesystem::u8path(text(p,"path",32700));
    require_local(target,"Save As needs an absolute path on a local drive");
    target=target.lexically_normal();
    require_plain_filename(target);
    if(!has_extension(target,".rpp"))throw Error("INVALID_PATH","Project files must use the .rpp extension");
    std::error_code ec;
    auto parent=std::filesystem::canonical(target.parent_path(),ec);
    if(ec || !std::filesystem::is_directory(parent))
        throw Error("DIRECTORY_NOT_FOUND","The destination directory must already exist");
    require_local(parent,"The resolved destination must remain on a local drive");
    target=parent/target.filename();
    for(int i=0;auto* open=EnumProjects(i,nullptr,0);++i){
        auto path=project_path(open);
        if(path.empty() || !same_file(path,target))continue;
        if(open==proj)throw Error("SAME_PROJECT_FILE","This is already the project file; use the save tool");
        throw Error("PROJECT_FILE_IN_USE","Another open project tab uses that file");
    }
    auto status=std::filesystem::symlink_status(target,ec);
    const bool existed=std::filesystem::exists(status);
    if(!existed && status.type()!=std::filesystem::file_type::not_found)
        throw Error("INVALID_PATH","Cannot inspect the destination");
    if(existed && !std::filesystem::is_regular_file(status))
        throw Error("INVALID_PATH","The destination exists and is not a regular file");
    if(existed && !overwrite)
        throw Error("OUTPUT_EXISTS","The file already exists; ask the user before passing overwrite=true");
    std::filesystem::file_time_type before{};
    if(existed)before=std::filesystem::last_write_time(target);
    // 8 = make this the file name of the project, as the Save As dialog does.
    Main_SaveProjectEx(proj,target.u8string().c_str(),8);
    // Same project under a new name, even if a check below fails: callers keep their ID.
    const auto now=project_path(proj);project_files[proj]=now.u8string();
    char header[17]{};
    {std::ifstream file(target,std::ios::binary);file.read(header,16);}
    if(std::string(header)!="<REAPER_PROJECT " ||
        (existed && std::filesystem::last_write_time(target)==before))
        throw Error("SAVE_FAILED","REAPER did not write the project; inspect the destination");
    if(!same_file(now,target))
        throw Error("SAVE_INCOMPLETE","The file was written but REAPER still uses the previous project path");
    return {{"saved",true},{"path",target.u8string()},{"overwritten",existed},
        {"dirty",IsProjectDirty(proj)!=0},{"media_copied",false}};
}
struct Operation {
    std::string access;
    bool undo;
    std::function<json(const json&)> run;
};
inline std::map<std::string,Operation> operations;
// Set only while the blocking render action runs; see render_monitor.hpp.
inline bool render_active = false;
inline bool allowed_during_render(const std::string& method) {
    return method=="render.status" || method=="render.cancel";
}
inline void add_project_operations() {
    operations["project.get"] = {"read",false,[](const json& args) {
        if (args.contains("project_id") && !args.at("project_id").is_null()) return project_info(project(args));
        refresh_projects();
        auto* p = EnumProjects(-1,nullptr,0);
        if (!p) throw Error("PROJECT_NOT_OPEN", "No active project");
        return project_info(p);
    }};
    operations["project.list"] = {"read",false,[](const json&) {
        refresh_projects(); json result = json::array();
        for (int i=0;auto* p=EnumProjects(i,nullptr,0);++i) result.push_back(project_info(p));
        return result;
    }};
    operations["project.save"] = {"destructive",false,[](const json& p) {
        auto* proj=project(p);
        if (project_path(proj).empty()) throw Error("UNSAVED_PROJECT", "Save the project once in REAPER before using this tool");
        Main_SaveProject(proj,false);
        if (IsProjectDirty(proj)) throw Error("SAVE_FAILED", "REAPER still reports unsaved changes");
        return json{{"saved",true}};
    }};
    operations["project.save_as"] = {"destructive",false,save_project_as};
    operations["project.undo"] = {"destructive",false,[](const json& p) {
        auto* proj=project(p);
        if (!Undo_CanUndo2(proj)) throw Error("NOTHING_TO_UNDO", "Undo history is empty");
        return json{{"changed",Undo_DoUndo2(proj)!=0}};
    }};
    operations["project.redo"] = {"destructive",false,[](const json& p) {
        auto* proj=project(p);
        if (!Undo_CanRedo2(proj)) throw Error("NOTHING_TO_REDO", "Redo history is empty");
        return json{{"changed",Undo_DoRedo2(proj)!=0}};
    }};
}
struct Undo {
    ReaProject* proj; std::string label;
    Undo(ReaProject* p,const std::string& method):proj(p),label("REAPER MCP: "+method) { Undo_BeginBlock2(proj); }
    ~Undo() { Undo_EndBlock2(proj,label.c_str(),-1); UpdateArrange(); }
};
inline json dispatch(const std::string& method,const json& p,const std::string& policy) {
    if (method=="bridge.info") {
        json caps=json::array(); for (auto& op:operations) caps.push_back(op.first);
        return {{"protocol_version",1},{"extension_version","0.1.0a1"},
            {"reaper_version",GetAppVersion()},{"policy",policy},{"capabilities",caps}};
    }
    auto it=operations.find(method);
    if (it==operations.end()) throw Error("METHOD_NOT_FOUND", "Unknown method");
    if (render_active && !allowed_during_render(method))
        throw Error("RENDER_ACTIVE", "REAPER is rendering; only status and cancel are available");
    auto& op=it->second;
    if (policy=="read-only" && op.access!="read") throw Error("PERMISSION_DENIED", "Extension is read-only");
    if ((op.access=="destructive" || op.access=="render") && policy!="full-control" && !p.value("confirm",false))
        throw Error("CONFIRMATION_REQUIRED", "Obtain user approval and pass confirm=true");
    if (op.undo) { Undo undo(project(p),method); return op.run(p); }
    return op.run(p);
}
}
