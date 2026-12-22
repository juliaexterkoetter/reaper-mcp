#include "bridge.hpp"
#define REAPERAPI_IMPLEMENT
#include "tracks.hpp"
#include "automation.hpp"
#include "analysis.hpp"
#include "environment.hpp"
#include <cstring>
#include <iostream>

struct FakeTrack{std::string guid;double gain=1;bool selected=false,envelope=false;};
struct FakeProject{std::string path;std::vector<std::unique_ptr<FakeTrack>> tracks;int play=0,undo=0;bool open=true;};
FakeProject tabs[2];
int visible=0,switches=0,actions=0,visible_during_action=-1;
bool switching_works=true;
std::filesystem::path base;
std::map<std::string,std::string> strings;
ReaProject* handle(FakeProject* p){return reinterpret_cast<ReaProject*>(p);}
FakeProject* fake(ReaProject* p){return reinterpret_cast<FakeProject*>(p);}
FakeTrack* fake(MediaTrack* t){return reinterpret_cast<FakeTrack*>(t);}
void require(bool condition,const std::string& message){if(!condition)throw std::runtime_error(message);}
void add_track(FakeProject& p,const std::string& guid){p.tracks.push_back(std::make_unique<FakeTrack>(FakeTrack{guid}));}
int main(){
    using namespace rmcp;
    base=std::filesystem::temp_directory_path()/("rmcp-multi-test-"+std::to_string(GetCurrentProcessId()));
    std::filesystem::create_directories(base);
    tabs[0].path=(base/"a.rpp").u8string();tabs[1].path=(base/"b.rpp").u8string();
    add_track(tabs[0],"{A1}");add_track(tabs[1],"{B1}");
    EnumProjects=[](int i,char* out,int size)->ReaProject*{
        FakeProject* found=nullptr;int index=0;
        if(i==-1 || i==0x40000000)found=&tabs[visible];
        else for(auto& tab:tabs)if(tab.open && index++==i)found=&tab;
        if(!found)return nullptr;
        if(out && size>static_cast<int>(found->path.size()))std::strcpy(out,found->path.c_str());
        return handle(found);};
    SelectProjectInstance=[](ReaProject* p){++switches;if(switching_works)visible=fake(p)==&tabs[0]?0:1;};
    GetPlayStateEx=[](ReaProject* p){return fake(p)->play;};
    GetProjectName=[](ReaProject*,char* out,int){std::strcpy(out,"Name");};
    GetProjectStateChangeCount=[](ReaProject*){return 1;};
    IsProjectDirty=[](ReaProject*){return 0;};
    CountTracks=[](ReaProject* p){return static_cast<int>(fake(p)->tracks.size());};
    GetTrack=[](ReaProject* p,int i){return reinterpret_cast<MediaTrack*>(fake(p)->tracks.at(i).get());};
    GetMasterTrack=[](ReaProject*)->MediaTrack*{return nullptr;};
    GetTrackName=[](MediaTrack*,char* out,int){std::strcpy(out,"Voz");return true;};
    GetSetMediaTrackInfo_String=[](MediaTrack* t,const char* key,char* out,bool set){
        if(!set && std::string(key)=="GUID")std::strcpy(out,fake(t)->guid.c_str());return true;};
    GetMediaTrackInfo_Value=[](MediaTrack* t,const char* key){return std::string(key)=="D_VOL"?fake(t)->gain:0.0;};
    SetMediaTrackInfo_Value=[](MediaTrack* t,const char* key,double v){if(std::string(key)=="D_VOL")fake(t)->gain=v;return true;};
    InsertTrackInProject=[](ReaProject* p,int,int){add_track(*fake(p),"{NEW}");};
    Undo_BeginBlock2=[](ReaProject* p){++fake(p)->undo;};Undo_EndBlock2=[](ReaProject*,const char*,int){};
    UpdateArrange=[](){};TrackList_AdjustWindows=[](bool){};PreventUIRefresh=[](int){};
    IsTrackSelected=[](MediaTrack* t){return fake(t)->selected;};SetTrackSelected=[](MediaTrack* t,bool on){fake(t)->selected=on;};
    SetOnlyTrackSelected=[](MediaTrack* t){fake(t)->selected=true;};
    GetTrackEnvelopeByChunkName=[](MediaTrack* t,const char*){return fake(t)->envelope?reinterpret_cast<TrackEnvelope*>(t):nullptr;};
    GetSetEnvelopeInfo_String=[](TrackEnvelope*,const char*,char* out,bool){std::strcpy(out,"1");return true;};
    GetEnvelopeName=[](TrackEnvelope*,char* out,int){std::strcpy(out,"Volume");return true;};
    CountEnvelopePoints=[](TrackEnvelope*){return 0;};GetEnvelopeScalingMode=[](TrackEnvelope*){return 0;};
    kbd_getTextFromCmd=[](int id,KbdSectionInfo*)->const char*{return id==41824?
        "File: Render project, using the most recent render settings":"Track: Toggle track volume envelope visible";};
    Main_OnCommandEx=[](int id,int,ReaProject* p){
        ++actions;visible_during_action=visible;
        if(id!=41824){for(auto& t:fake(p)->tracks)if(t->selected)t->envelope=true;return;}
        std::ofstream(std::filesystem::u8path(strings["RENDER_FILE"])/"render.wav")<<"fake test output";};
    GetSetProjectInfo=[](ReaProject*,const char*,double,bool){return 0.0;};
    GetSetProjectInfo_String=[](ReaProject* p,const char* key,char* value,bool set){
        // Observed in REAPER 7.84: a hidden project does not report its targets.
        if(std::string(key)=="RENDER_TARGETS" && fake(p)!=&tabs[visible])return false;
        if(set)strings[key]=value;
        else if(std::string(key)=="RENDER_TARGETS")std::strcpy(value,(std::filesystem::u8path(strings["RENDER_FILE"])/"render.wav").u8string().c_str());
        else std::strcpy(value,strings[key].c_str());return true;};
    Main_SaveProjectEx=[](ReaProject* p,const char* path,int){
        std::ofstream(std::filesystem::u8path(path),std::ios::binary)<<"<REAPER_PROJECT 0.1 \"7.80\"\n>\n";fake(p)->path=path;};
    add_project_operations();add_track_operations();add_automation_operations();add_render_operations();add_analysis_operations();
    auto call=[&](const std::string& method,json args){args["confirm"]=true;return dispatch(method,args,"confirm-destructive");};
    auto code=[&](const std::string& method,const json& args){
        try{call(method,args);return std::string("accepted");}catch(const Error& e){return e.code;}};
    try{
        auto listed=call("project.list",json::object());
        const auto a=listed.at(0).at("project_id"),b=listed.at(1).at("project_id");
        require(a!=b && listed.at(0).at("active")==true && listed.at(1).at("active")==false,"tabs not distinguished");
        require(listed.at(1).at("path")==tabs[1].path,"wrong path");
        require(call("project.get",json::object()).at("project_id")==a,"visible project not reported");
        require(call("project.get",{{"project_id",nullptr}}).at("project_id")==a,"null must mean visible");
        require(call("project.get",{{"project_id",b}}).at("project_id")==b,"background project not inspected");

        // Two sessions interleave edits while the user only sees the first tab.
        call("tracks.volume",{{"project_id",b},{"track","Voz"},{"volume_db",-6.0}});
        call("tracks.volume",{{"project_id",a},{"track","Voz"},{"volume_db",-12.0}});
        require(std::abs(20*std::log10(tabs[0].tracks[0]->gain)+12)<1e-9 && std::abs(20*std::log10(tabs[1].tracks[0]->gain)+6)<1e-9,"edit crossed projects");
        require(tabs[0].undo==1 && tabs[1].undo==1,"undo recorded in the wrong project");
        require(code("tracks.get",{{"project_id",a},{"track","{B1}"}})=="TRACK_NOT_FOUND","track leaked between projects");
        call("tracks.create",{{"project_id",b},{"name","Nova"}});
        require(tabs[0].tracks.size()==1 && tabs[1].tracks.size()==2,"track created in the visible project");
        require(switches==0 && visible==0,"plain edits must not switch tabs");
        visible=1;require(call("tracks.list",{{"project_id",a}}).size()==1,"ID did not survive a tab switch");visible=0;

        // Built-in actions show the target only while they run.
        json envelope={{"project_id",b},{"track","{B1}"},{"kind","volume"}};
        tabs[0].play=1;
        require(code("automation.create_track_envelope",envelope)=="ACTIVE_PROJECT_BUSY" && !actions && !switches,"playback interrupted");
        tabs[0].play=0;switching_works=false;
        require(code("automation.create_track_envelope",envelope)=="PROJECT_SWITCH_FAILED" && !actions,"action ran on the wrong tab");
        switching_works=true;
        require(call("automation.create_track_envelope",envelope).at("created")==true,"background envelope not created");
        require(visible_during_action==1 && visible==0 && !tabs[0].tracks[0]->envelope,"visible tab not restored");

        // Each project keeps its own render result.
        auto render=[&](const json& id){return call("render.start",{{"project_id",id},{"output_directory",(base/"out").u8string()}});};
        auto status=[&](const json& id){return call("render.status",{{"project_id",id}});};
        const auto job=render(b).at("job_id");
        require(status(a).at("state")=="idle" && status(a).at("other_project_rendering")==true,"job leaked");
        require(status(b).at("state")=="queued" && status(b).at("other_project_rendering")==false,"own job missing");
        require(code("render.cancel",{{"project_id",a},{"job_id",job}})=="JOB_NOT_FOUND","another project cancelled the job");
        require(code("render.start",{{"project_id",a}})=="RENDER_BUSY","queued job replaced");
        run_pending_render();
        require(status(b).at("state")=="output-produced" && visible_during_action==1 && visible==0,"background render failed");
        Sleep(20);render(a);run_pending_render();
        require(status(a).at("state")=="output-produced" && status(a).at("job_id")!=job && status(b).at("job_id")==job,"earlier result lost");
        require(render_job_for({{"project_id",b}}).at("target")!=render_job_for({{"project_id",a}}).at("target"),"results mixed");

        // A closed tab or a different file in the same tab invalidates the ID.
        const auto renamed=(base/"b2.rpp").u8string();
        call("project.save_as",{{"project_id",b},{"path",renamed}});
        require(same_file(std::filesystem::u8path(tabs[1].path),std::filesystem::u8path(renamed)) && tabs[0].path==(base/"a.rpp").u8string() && call("project.get",{{"project_id",b}}).at("path")==tabs[1].path,"Save As lost the ID or used the visible tab");
        tabs[1].path=(base/"other.rpp").u8string();
        require(code("tracks.list",{{"project_id",b}})=="PROJECT_CHANGED","replaced project accepted");
        const auto c=call("project.list",json::object()).at(1).at("project_id");
        tabs[1].open=false;
        require(code("tracks.list",{{"project_id",c}})=="PROJECT_CHANGED","closed project accepted");
        require(call("tracks.list",{{"project_id",a}}).size()==1,"closing one tab affected the other");
        std::filesystem::remove_all(base);std::cout<<"Multiple project checks passed\n";return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';std::error_code ec;std::filesystem::remove_all(base,ec);return 1;}
}
