#pragma once
#include "fx.hpp"
#include "render_monitor.hpp"
namespace rmcp {
inline std::string project_string(ReaProject* proj,const char* key) {
    std::vector<char> buf(1024*1024,0);
    if(!GetSetProjectInfo_String(proj,key,buf.data(),false))throw Error("READ_FAILED","Cannot read project setting");
    return buf.data();
}
inline void set_project_string(ReaProject* proj,const char* key,std::string value) {
    if(!GetSetProjectInfo_String(proj,key,value.data(),true))throw Error("EDIT_FAILED","Cannot set project setting");
}
inline json render_settings(ReaProject* proj) {
    return {{"sample_rate",GetSetProjectInfo(proj,"RENDER_SRATE",0,false)},
        {"channels",GetSetProjectInfo(proj,"RENDER_CHANNELS",0,false)},
        {"bounds",GetSetProjectInfo(proj,"RENDER_BOUNDSFLAG",0,false)},
        {"start_seconds",GetSetProjectInfo(proj,"RENDER_STARTPOS",0,false)},
        {"end_seconds",GetSetProjectInfo(proj,"RENDER_ENDPOS",0,false)},
        {"settings_flags",GetSetProjectInfo(proj,"RENDER_SETTINGS",0,false)},
        {"output_directory",project_string(proj,"RENDER_FILE")},
        {"pattern",project_string(proj,"RENDER_PATTERN")}};
}
inline json render_job={{"state","idle"}};
inline json pending_render;
// Last ended job of each project, so one session never reads another project's result.
inline std::map<std::string,json> ended_renders;
inline json render_job_for(const json& p) {
    const auto id=p.at("project_id").get<std::string>();
    if(render_job.value("project_id","")==id)return render_job;
    auto it=ended_renders.find(id);
    return it==ended_renders.end()?json{{"state","idle"}}:it->second;
}
struct RenderProgress {
    unsigned long long started=0,expected_bytes=0;
    std::set<HWND> dialogs_before,questions_before;
    bool cancel_requested=false,answered=false;
};
inline RenderProgress render_progress;
// Expected size of an uncompressed WAV, or 0 when it cannot be derived honestly.
inline unsigned long long expected_render_bytes(ReaProject* proj) {
    const int bits=wav_bits(project_string(proj,"RENDER_FORMAT"));
    double rate=GetSetProjectInfo(proj,"RENDER_SRATE",0,false);
    if(rate<=0 && GetSetProjectInfo(proj,"PROJECT_SRATE_USE",0,false)!=0)
        rate=GetSetProjectInfo(proj,"PROJECT_SRATE",0,false);
    const double channels=GetSetProjectInfo(proj,"RENDER_CHANNELS",0,false);
    const int bounds=static_cast<int>(GetSetProjectInfo(proj,"RENDER_BOUNDSFLAG",0,false));
    double start=0,end=0;
    if(bounds==0){start=GetSetProjectInfo(proj,"RENDER_STARTPOS",0,false);end=GetSetProjectInfo(proj,"RENDER_ENDPOS",0,false);}
    else if(bounds==1)end=GetProjectLength(proj);
    else GetSet_LoopTimeRange2(proj,false,false,&start,&end,false);
    double seconds=end-start;
    if(static_cast<int>(GetSetProjectInfo(proj,"RENDER_TAILFLAG",0,false))&(1<<bounds))
        seconds+=GetSetProjectInfo(proj,"RENDER_TAILMS",0,false)/1000;
    const double bytes=seconds*rate*channels*bits/8;
    return std::isfinite(bytes) && bytes>=1 && bytes<1e15 ? static_cast<unsigned long long>(bytes) : 0;
}
inline json render_status() {
    auto result=render_job;
    if(result.at("state")!="running")return result;
    result["cancel_requested"]=render_progress.cancel_requested;
    result["elapsed_seconds"]=static_cast<double>(GetTickCount64()-render_progress.started)/1000;
    auto size=live_file_size(std::filesystem::u8path(result.at("target").get<std::string>()));
    result["bytes_written"]=size?json(*size):json(nullptr);
    result["estimated_percent"]=nullptr;
    if(size && render_progress.expected_bytes)
        result["estimated_percent"]=std::min(99.0,std::floor(1000.0*static_cast<double>(*size)/
            static_cast<double>(render_progress.expected_bytes))/10);
    return result;
}
inline json cancel_render(const json& p) {
    auto* proj=project(p);
    if(render_job.value("project_id","")!=p.at("project_id") || render_job.value("job_id","")!=text(p,"job_id",256))
        throw Error("JOB_NOT_FOUND","This is not the current render job; read the status again");
    const auto state=render_job.at("state").get<std::string>();
    if(state=="queued"){
        pending_render=nullptr;render_job["state"]="cancelled";
        std::error_code ec; // Removes the reserved directory only while it is empty.
        std::filesystem::remove(std::filesystem::u8path(render_job.at("output_directory").get<std::string>()),ec);
        return render_job;
    }
    if(state!="running")throw Error("RENDER_NOT_ACTIVE","The render already ended; read its status");
    if(render_progress.cancel_requested)return render_status();
    // 0x40000000 = the project being rendered, per the SDK.
    if(EnumProjects(0x40000000,nullptr,0)!=proj)
        throw Error("CANCEL_UNAVAILABLE","REAPER does not report this project as rendering; use its render window");
    std::vector<HWND> opened;
    for(auto* window:cancellable_dialogs())if(!render_progress.dialogs_before.count(window))opened.push_back(window);
    if(opened.size()!=1)
        throw Error("CANCEL_UNAVAILABLE","The render window could not be identified; cancel it in REAPER");
    if(!PostMessageW(opened[0],WM_COMMAND,MAKEWPARAM(IDCANCEL,BN_CLICKED),
        reinterpret_cast<LPARAM>(GetDlgItem(opened[0],IDCANCEL))))
        throw Error("CANCEL_UNAVAILABLE","The render window did not accept the request; cancel it in REAPER");
    render_progress.cancel_requested=true;
    return render_status();
}
// The cancel already expressed the user's intent, so the follow-up question must not
// leave REAPER blocked. Yes keeps the partial file: this bridge deletes no media.
inline void keep_partial_output() {
    if(!render_progress.cancel_requested || render_progress.answered)return;
    std::vector<HWND> opened;
    for(auto* window:yes_no_dialogs())if(!render_progress.questions_before.count(window))opened.push_back(window);
    if(opened.size()!=1)return;
    render_progress.answered=PostMessageW(opened[0],WM_COMMAND,MAKEWPARAM(IDYES,BN_CLICKED),
        reinterpret_cast<LPARAM>(GetDlgItem(opened[0],IDYES)))!=0;
}
inline void validate_render(ReaProject* proj) {
    int settings=static_cast<int>(GetSetProjectInfo(proj,"RENDER_SETTINGS",0,false));
    int bounds=static_cast<int>(GetSetProjectInfo(proj,"RENDER_BOUNDSFLAG",0,false));
    if((settings&(1|2|8|32|64|128|4096|8192|(8<<16))) || bounds<0 || bounds>2 ||
        GetSetProjectInfo(proj,"RENDER_ADDTOPROJ",0,false)!=0 || !project_string(proj,"RENDER_FORMAT2").empty())
        throw Error("UNSUPPORTED_RENDER_MODE","Use single master-mix render, no secondary format or add-to-project");
    const char* label=kbd_getTextFromCmd(41824,nullptr);
    auto name=lowercase(label?label:"");
    if(name.find("render project")==std::string::npos || name.find("most recent render settings")==std::string::npos)
        throw Error("UNSUPPORTED_RENDER_ACTION","This REAPER build/language does not expose the verified render action");
}
struct RestoreRender {
    ReaProject* proj;std::string file,pattern,extra;double sample_rate;
    explicit RestoreRender(ReaProject* p):proj(p),file(project_string(p,"RENDER_FILE")),
        pattern(project_string(p,"RENDER_PATTERN")),extra(project_string(p,"RENDER_EXTRAFILEDIR")),
        sample_rate(GetSetProjectInfo(p,"RENDER_SRATE",0,false)){}
    ~RestoreRender(){
        GetSetProjectInfo_String(proj,"RENDER_FILE",file.data(),true);
        GetSetProjectInfo_String(proj,"RENDER_PATTERN",pattern.data(),true);
        GetSetProjectInfo_String(proj,"RENDER_EXTRAFILEDIR",extra.data(),true);
        // The render action resolves an automatic rate (0) to the device rate.
        GetSetProjectInfo(proj,"RENDER_SRATE",sample_rate,true);
    }
};
inline void run_pending_render() {
    if(pending_render.is_null())return;
    auto args=pending_render;pending_render=nullptr;
    try {
        auto* proj=project(args);
        // REAPER reports RENDER_TARGETS only for the visible project.
        VisibleProject visible(proj);validate_render(proj);RestoreRender restore(proj);
        auto root=std::filesystem::u8path(render_job.at("output_directory").get<std::string>());
        set_project_string(proj,"RENDER_FILE",root.u8string());
        set_project_string(proj,"RENDER_PATTERN","render");
        set_project_string(proj,"RENDER_EXTRAFILEDIR",root.u8string());
        auto targets=project_string(proj,"RENDER_TARGETS");
        // REAPER 7.84 can terminate its semicolon-separated list with a delimiter.
        // Remove only that terminator; empty or additional entries remain invalid.
        if(!targets.empty() && targets.back()==';')targets.pop_back();
        // Exactly one primary output, entirely inside the newly-created directory.
        if(targets.empty() || targets.find(';')!=std::string::npos)throw Error("UNSAFE_RENDER_TARGET","Expected one render target");
        auto target=std::filesystem::u8path(targets).lexically_normal();
        if(target.parent_path()!=root || std::filesystem::exists(target))throw Error("UNSAFE_RENDER_TARGET","Render target is outside the reserved directory or already exists");
        render_progress={GetTickCount64(),has_extension(target,".wav")?expected_render_bytes(proj):0,cancellable_dialogs(),yes_no_dialogs()};
        render_attention=keep_partial_output;
        render_job["state"]="running";render_job["target"]=target.u8string();
        {RenderPump pump;Main_OnCommandEx(41824,0,proj);}
        render_job["elapsed_seconds"]=static_cast<double>(GetTickCount64()-render_progress.started)/1000;
        if(render_progress.cancel_requested){
            std::error_code ec;auto bytes=std::filesystem::file_size(target,ec);
            render_job["state"]="cancelled";render_job["bytes"]=ec?json(nullptr):json(bytes);
            render_job["note"]="Cancellation was requested. Any file left in the output directory may be partial.";
            return;
        }
        if(!std::filesystem::is_regular_file(target) || std::filesystem::file_size(target)==0)
            throw Error("RENDER_FAILED","No nonempty output was produced; render may have been cancelled");
        render_job["state"]="output-produced";
        render_job["bytes"]=std::filesystem::file_size(target);
        render_job["note"]="Output exists; audition it. Plugin/render quality is not automatically verified.";
    }catch(const Error& e){render_job["state"]="failed";render_job["error"]={{"code",e.code},{"message",e.what()}};}
    catch(...){render_job["state"]="failed";render_job["error"]={{"code","RENDER_FAILED"},{"message","Render failed; inspect REAPER and output directory"}};}
}
inline void add_render_operations() {
    operations["render.settings"]={"read",false,[](const json& p){return render_settings(project(p));}};
    operations["render.set_settings"]={"write",true,[](const json& p){auto* proj=project(p);
        int rate=integer(p,"sample_rate",8000,384000),channels=integer(p,"channels",1,64);
        GetSetProjectInfo(proj,"RENDER_SRATE",rate,true);GetSetProjectInfo(proj,"RENDER_CHANNELS",channels,true);return render_settings(proj);}};
    operations["render.status"]={"read",false,[](const json& p){project(p);
        const bool busy=render_active || !pending_render.is_null(),mine=render_job.value("project_id","")==p.at("project_id");
        auto result=mine?render_status():render_job_for(p);
        result["other_project_rendering"]=busy && !mine;return result;}};
    operations["render.cancel"]={"write",false,cancel_render};
    operations["render.start"]={"render",false,[](const json& p){auto* proj=project(p);
        if(!pending_render.is_null())throw Error("RENDER_BUSY","A render is already queued");
        validate_render(proj);
        const auto path=project_path(proj);
        if(path.empty())throw Error("UNSAVED_PROJECT","Save the project once before rendering");
        std::filesystem::path parent;
        if(p.contains("output_directory") && !p.at("output_directory").is_null()) parent=std::filesystem::u8path(text(p,"output_directory",32700));
        else {auto configured=project_string(proj,"RENDER_FILE");parent=configured.empty()?std::filesystem::path("renders"):std::filesystem::u8path(configured);
            if(parent.is_relative())parent=path.parent_path()/parent;}
        require_local(parent,"Render output must be an absolute local filesystem directory");
        std::filesystem::create_directories(parent);parent=std::filesystem::canonical(parent);
        require_local(parent,"Resolved render output must remain on a local filesystem");
        auto name="reaper-mcp-"+std::to_string(GetCurrentProcessId())+"-"+std::to_string(GetTickCount64());auto root=parent/name;
        if(!std::filesystem::create_directory(root))throw Error("OUTPUT_EXISTS","Output reservation failed; inspect before retrying");
        if(render_job.contains("project_id"))ended_renders[render_job.at("project_id").get<std::string>()]=render_job;
        render_job={{"state","queued"},{"project_id",p.at("project_id")},{"job_id",name},{"output_directory",root.u8string()}};pending_render=p;return render_job;
    }};
}
}
