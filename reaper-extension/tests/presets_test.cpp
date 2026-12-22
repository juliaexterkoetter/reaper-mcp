#include "bridge.hpp"
#define REAPERAPI_IMPLEMENT
#include "presets.hpp"
#include <cstring>
#include <iostream>
#include <memory>

struct FakeFX{GUID guid;std::string name,preset;};
struct FakeTrack{std::string guid;std::vector<std::unique_ptr<FakeFX>> fx;};
std::vector<std::unique_ptr<FakeTrack>> tracks;
std::filesystem::path base,preset_file;
std::string resource,added_name,opened;
const std::vector<std::string> presets={"Piano","Viol\xC3\xA3o"};
bool host_works=true;
unsigned long next_guid=0;
FakeTrack* fake(MediaTrack* t){return reinterpret_cast<FakeTrack*>(t);}
void require(bool condition,const std::string& message){if(!condition)throw std::runtime_error(message);}
void add_fx(FakeTrack& t,const std::string& name){auto fx=std::make_unique<FakeFX>();fx->guid.Data1=++next_guid;fx->name=name;t.fx.push_back(std::move(fx));}
void add_track(const std::string& guid){auto t=std::make_unique<FakeTrack>();t->guid=guid;tracks.push_back(std::move(t));}
int main(){
    using namespace rmcp;
    base=std::filesystem::temp_directory_path()/("rmcp-presets-test-"+std::to_string(GetCurrentProcessId()));
    std::filesystem::create_directories(base/"FXChains"/"Teclas");std::filesystem::create_directories(base/"TrackTemplates");
    for(const auto& path:{base/"FXChains"/"Teclas"/"Piano.RfxChain",base/"FXChains"/"notes.txt",base/"outside.RfxChain",base/"TrackTemplates"/"Kontakt.RTrackTemplate"})
        std::ofstream(path)<<"test fixture";
    preset_file=base/"presets.ini";
    std::ofstream(preset_file,std::ios::binary)<<"[General]\r\nNbPresets=2\r\nName=ignored\r\n[Preset0]\r\nData=4E616D653D\r\nName=Piano\r\n[Preset1]\r\nName=Viol\xC3\xA3o\r\n";
    resource=base.u8string();GetResourcePath=[]()->const char*{return resource.c_str();};
    add_track("{T}");add_fx(*tracks[0],"Kontakt");
    EnumProjects=[](int i,char*,int)->ReaProject*{return i==0||i==-1?reinterpret_cast<ReaProject*>(1):nullptr;};
    CountTracks=[](ReaProject*){return static_cast<int>(tracks.size());};
    GetTrack=[](ReaProject*,int i){return reinterpret_cast<MediaTrack*>(tracks[i].get());};
    GetTrackName=[](MediaTrack*,char* out,int){std::strcpy(out,"Track");return true;};
    GetSetMediaTrackInfo_String=[](MediaTrack* t,const char*,char* out,bool){std::strcpy(out,fake(t)->guid.c_str());return true;};
    GetMediaTrackInfo_Value=[](MediaTrack*,const char*){return 0.0;};
    guidToString=[](const GUID* guid,char* out){std::strcpy(out,("{FX"+std::to_string(guid->Data1)+"}").c_str());};
    TrackFX_GetCount=[](MediaTrack* t){return static_cast<int>(fake(t)->fx.size());};
    TrackFX_GetFXGUID=[](MediaTrack* t,int i){return &fake(t)->fx[i]->guid;};
    TrackFX_GetFXName=[](MediaTrack* t,int i,char* out,int){std::strcpy(out,fake(t)->fx[i]->name.c_str());return true;};
    TrackFX_GetEnabled=[](MediaTrack*,int){return true;};TrackFX_GetNumParams=[](MediaTrack*,int){return 0;};
    TrackFX_GetPreset=[](MediaTrack* t,int i,char* out,int){std::strcpy(out,fake(t)->fx[i]->preset.c_str());return !fake(t)->fx[i]->preset.empty();};
    TrackFX_GetPresetIndex=[](MediaTrack* t,int i,int* total){*total=static_cast<int>(presets.size());
        for(size_t n=0;n<presets.size();++n)if(presets[n]==fake(t)->fx[i]->preset)return static_cast<int>(n);return -1;};
    TrackFX_SetPreset=[](MediaTrack* t,int i,const char* name){
        for(const auto& known:presets)if(known==name){fake(t)->fx[i]->preset=known;return true;}return false;};
    TrackFX_SetPresetByIndex=[](MediaTrack* t,int i,int index){fake(t)->fx[i]->preset=presets.at(index);return true;};
    TrackFX_GetUserPresetFilename=[](MediaTrack*,int,char* out,int){std::strcpy(out,preset_file.u8string().c_str());};
    TrackFX_AddByName=[](MediaTrack* t,const char* name,bool input,int mode){
        require(!input && mode==-1,"wrong insertion mode");added_name=name;if(!host_works)return -1;
        add_fx(*fake(t),"Kontakt");add_fx(*fake(t),"ReaEQ");return 1;};
    Main_openProject=[](const char* path){opened=path;if(!host_works)return;add_track("{NEW}");add_fx(*tracks.back(),"Kontakt");};
    Undo_BeginBlock2=[](ReaProject*){};Undo_EndBlock2=[](ReaProject*,const char*,int){};UpdateArrange=[](){};
    refresh_projects();add_preset_operations();
    const auto id=project_ids.begin()->second;
    try{
        auto call=[&](const std::string& method,json args,const char* policy="confirm-destructive"){
            args["project_id"]=id;args["track"]="{T}";args["fx"]="{FX1}";return dispatch(method,args,policy);};
        auto code=[&](const std::string& method,const json& args,const char* policy="confirm-destructive"){
            try{call(method,args,policy);return std::string("accepted");}catch(const Error& e){return e.code;}};
        auto list=call("fx.presets",json::object(),"read-only");
        require(list.at("user_presets").size()==2 && list.at("user_presets").at(1)=="Viol\xC3\xA3o","preset names misread");
        require(list.at("current").at("index").is_null() && list.at("current").at("total")==2,"missing preset invented");
        require(call("fx.set_preset",{{"name","Viol\xC3\xA3o"},{"index",nullptr}}).at("preset").at("index")==1,"preset by name failed");
        require(call("fx.set_preset",{{"index",0}}).at("preset").at("name")=="Piano","preset by index failed");
        require(code("fx.set_preset",{{"name","Unknown"}})=="PRESET_NOT_FOUND" && tracks[0]->fx[0]->preset=="Piano","unknown preset accepted");
        require(code("fx.set_preset",{{"index",2}})=="INVALID_PARAMETER" && code("fx.set_preset",json::object())=="INVALID_PARAMETER","bad selector accepted");
        require(code("fx.set_preset",{{"name","C:\\x\\a.vstpreset"}})=="INVALID_PARAMETER","preset path accepted");
        require(code("fx.set_preset",{{"index",0}},"read-only")=="PERMISSION_DENIED","policy bypass");

        auto chain=call("fx.add_chain",{{"chain","Teclas/Piano.RfxChain"}});
        require(chain.at("added").size()==2 && chain.at("added").at(0).at("guid")=="{FX2}","existing FX reported as added");
        require(added_name=="Teclas\\Piano.RfxChain","wrong chain name");
        added_name.clear();
        for(const auto* bad:{"../outside.RfxChain","Teclas/../../outside.RfxChain","C:/outside.RfxChain","/outside.RfxChain","//server/a.RfxChain","notes.txt","Teclas/Piano.RfxChain:x"})
            require(code("fx.add_chain",{{"chain",bad}})=="INVALID_PATH",std::string("accepted ")+bad);
        require(code("fx.add_chain",{{"chain","none.RfxChain"}})=="FILE_NOT_FOUND" && added_name.empty(),"missing chain reached the host");

        auto inserted=call("tracks.insert_template",{{"template","Kontakt.RTrackTemplate"}});
        require(inserted.at("tracks").size()==1 && inserted.at("tracks").at(0).at("guid")=="{NEW}" && inserted.at("tracks").at(0).at("fx").at(0).at("name")=="Kontakt","wrong template result");
        // A plain template path only: a prefix or project file would replace the open project.
        require(std::filesystem::u8path(opened).filename()=="Kontakt.RTrackTemplate" && std::filesystem::u8path(opened).is_absolute(),"wrong template path");
        opened.clear();
        require(code("tracks.insert_template",{{"template","Teclas/Piano.RfxChain"}})=="INVALID_PATH" && opened.empty(),"other file type opened");
        host_works=false;
        require(code("fx.add_chain",{{"chain","Teclas/Piano.RfxChain"}})=="EDIT_FAILED" && code("tracks.insert_template",{{"template","Kontakt.RTrackTemplate"}})=="EDIT_FAILED","silent failure accepted");
        std::filesystem::remove_all(base);std::cout<<"Preset and template checks passed\n";return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';std::error_code ec;std::filesystem::remove_all(base,ec);return 1;}
}
