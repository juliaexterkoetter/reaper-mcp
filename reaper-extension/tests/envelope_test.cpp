#include "bridge.hpp"
#define REAPERAPI_IMPLEMENT
#include "automation.hpp"
#include <cstring>
#include <iostream>

struct FakeEnvelope{std::string guid;bool active=true,visible=true;int points=1;};
struct FakeTrack{std::string guid;bool selected=false;std::map<std::string,FakeEnvelope> envelopes;};
FakeTrack tracks[2]={{"{A}",false,{}},{"{B}",true,{}}},master{"{M}",true,{}};
std::string label_prefix="Track: ";
int flag_writes=0;
bool action_works=true,setter_works=true;
int actions=0,refresh=0,undo_depth=0,undo_blocks=0;
MediaTrack* handle(FakeTrack* t){return reinterpret_cast<MediaTrack*>(t);}
FakeTrack* fake(MediaTrack* t){return reinterpret_cast<FakeTrack*>(t);}
void require(bool condition,const std::string& message){if(!condition)throw std::runtime_error(message);}
const std::map<int,std::pair<std::string,std::string>> host_actions={
    {40406,{"Toggle track volume envelope visible","<VOLENV2"}},{40407,{"Toggle track pan envelope visible","<PANENV2"}},
    {40408,{"Toggle track pre-FX volume envelope visible","<VOLENV"}},{40409,{"Toggle track pre-FX pan envelope visible","<PANENV"}}};
int main(){
    using namespace rmcp;
    EnumProjects=[](int i,char*,int)->ReaProject*{return i==0||i==-1?reinterpret_cast<ReaProject*>(1):nullptr;};
    CountTracks=[](ReaProject*){return 2;};
    GetTrack=[](ReaProject*,int i){return handle(&tracks[i]);};
    GetMasterTrack=[](ReaProject*){return handle(&master);};
    GetTrackName=[](MediaTrack* t,char* out,int){std::strcpy(out,fake(t)->guid.c_str());return true;};
    GetSetMediaTrackInfo_String=[](MediaTrack* t,const char*,char* out,bool){std::strcpy(out,fake(t)->guid.c_str());return true;};
    IsTrackSelected=[](MediaTrack* t){return fake(t)->selected;};
    SetTrackSelected=[](MediaTrack* t,bool on){fake(t)->selected=on;};
    SetOnlyTrackSelected=[](MediaTrack* t){for(auto* x:{&tracks[0],&tracks[1],&master})x->selected=handle(x)==t;};
    PreventUIRefresh=[](int n){refresh+=n;};TrackList_AdjustWindows=[](bool){};UpdateArrange=[](){};
    Undo_BeginBlock2=[](ReaProject*){++undo_depth;++undo_blocks;};Undo_EndBlock2=[](ReaProject*,const char*,int){--undo_depth;};
    GetTrackEnvelopeByChunkName=[](MediaTrack* t,const char* key)->TrackEnvelope*{
        auto it=fake(t)->envelopes.find(key);return it==fake(t)->envelopes.end()?nullptr:reinterpret_cast<TrackEnvelope*>(&it->second);};
    GetSetEnvelopeInfo_String=[](TrackEnvelope* e,const char* key,char* value,bool set){
        auto* env=reinterpret_cast<FakeEnvelope*>(e);const std::string k=key;
        if(k=="GUID"){std::strcpy(value,env->guid.c_str());return true;}
        bool& flag=k=="ACTIVE"?env->active:env->visible;
        if(set){if(!setter_works)return false;++flag_writes;flag=value[0]=='1';}else std::strcpy(value,flag?"1":"0");return true;};
    GetEnvelopeName=[](TrackEnvelope*,char* out,int){std::strcpy(out,"Envelope");return true;};
    CountEnvelopePoints=[](TrackEnvelope* e){return reinterpret_cast<FakeEnvelope*>(e)->points;};
    GetEnvelopeScalingMode=[](TrackEnvelope*){return 0;};
    kbd_getTextFromCmd=[](int id,KbdSectionInfo*)->const char*{
        static std::string text;auto it=host_actions.find(id);text=it==host_actions.end()?"":label_prefix+it->second.first;return text.c_str();};
    Main_OnCommandEx=[](int id,int,ReaProject*){
        ++actions;require(refresh==1 && undo_depth==1,"action outside its guards");
        if(!action_works)return;
        for(auto* t:{&tracks[0],&tracks[1],&master})if(t->selected){
            const auto& chunk=host_actions.at(id).second;auto it=t->envelopes.find(chunk);
            if(it==t->envelopes.end())t->envelopes[chunk]={"{ENV"+chunk+t->guid+"}"};else it->second.visible=!it->second.visible;}};
    static GUID fx_guid{};TrackFX_GetCount=[](MediaTrack*){return 1;};TrackFX_GetFXGUID=[](MediaTrack*,int){return &fx_guid;};
    guidToString=[](const GUID*,char* out){std::strcpy(out,"{FX}");};TrackFX_GetNumParams=[](MediaTrack*,int){return 3;};
    TrackFX_GetParamName=[](MediaTrack*,int,int,char* out,int){std::strcpy(out,"Cutoff");return true;};
    TrackFX_GetFormattedParamValue=[](MediaTrack*,int,int,char* out,int){std::strcpy(out,"1 kHz");return true;};
    TrackFX_GetParamNormalized=[](MediaTrack*,int,int){return .5;};
    GetFXEnvelope=[](MediaTrack* t,int fx,int param,bool create)->TrackEnvelope*{
        const auto key=std::to_string(fx)+":"+std::to_string(param);auto& all=fake(t)->envelopes;auto it=all.find(key);
        if(it==all.end()){if(!create || param==2)return nullptr;all[key]={"{FXENV}"};it=all.find(key);}
        else if(create)it->second.active=true;
        return reinterpret_cast<TrackEnvelope*>(&it->second);};
    refresh_projects();add_automation_operations();
    const auto id=project_ids.begin()->second;
    try{
        auto call=[&](const std::string& method,json args,const char* policy="confirm-destructive"){
            args["project_id"]=id;args["track"]="{A}";return dispatch("automation."+method,args,policy);};
        auto code=[&](const std::string& method,const json& args,const char* policy="confirm-destructive"){
            try{call(method,args,policy);return std::string("accepted");}catch(const Error& e){return e.code;}};
        for(const auto* kind:{"volume","pan","volume_pre_fx","pan_pre_fx"}){
            const int before=actions;auto env=call("create_track_envelope",{{"kind",kind}});
            require(env.at("created")==true && env.at("activated")==false && env.at("active")==true && env.at("visible")==true,"creation not reported");
            require(actions==before+1 && !tracks[0].selected && tracks[1].selected && master.selected,"selection not restored");
            require(tracks[1].envelopes.empty() && master.envelopes.empty(),"another track was edited");
        }
        require(tracks[0].envelopes.size()==4 && refresh==0 && undo_blocks==4 && undo_depth==0,"guards unbalanced");
        require(tracks[0].envelopes.count("<VOLENV2") && tracks[0].envelopes.at("<VOLENV2").guid==call("create_track_envelope",{{"kind","volume"}}).at("guid"),"wrong envelope");
        require(actions==4,"existing envelope was toggled");
        auto& hidden=tracks[0].envelopes.at("<PANENV2");hidden.active=hidden.visible=false;hidden.points=9;
        auto env=call("create_track_envelope",{{"kind","pan"}});
        require(env.at("created")==false && env.at("activated")==true && env.at("point_count")==9 && hidden.active && hidden.visible,"existing envelope not activated");
        hidden.active=false;setter_works=false;
        require(code("create_track_envelope",{{"kind","pan"}})=="EDIT_FAILED","failed activation accepted");setter_works=true;
        tracks[0].envelopes.clear();
        label_prefix="Faixa: ";require(code("create_track_envelope",{{"kind","volume"}})=="UNSUPPORTED_ENVELOPE_ACTION" && actions==4,"unverified action ran");
        label_prefix="Track: ";action_works=false;
        require(code("create_track_envelope",{{"kind","volume"}})=="EDIT_FAILED" && tracks[1].selected && !tracks[0].selected && refresh==0,"silent failure accepted");
        require(code("create_track_envelope",{{"kind","tempo"}})=="INVALID_PARAMETER","unknown kind accepted");
        require(code("create_track_envelope",{{"kind","volume"}},"read-only")=="PERMISSION_DENIED","policy bypass");
        flag_writes=0;env=call("create_fx_envelope",{{"fx","{FX}"},{"parameter",1}});
        require(flag_writes==2,"new FX envelope left without an undo point");
        require(env.at("created")==true && env.at("parameter").at("name")=="Cutoff","FX envelope not created");
        require(call("create_fx_envelope",{{"fx","{FX}"},{"parameter",1}}).at("created")==false,"existing FX envelope recreated");
        require(code("create_fx_envelope",{{"fx","{FX}"},{"parameter",2}})=="EDIT_FAILED","missing FX envelope accepted");
        require(code("create_fx_envelope",{{"fx","{FX}"},{"parameter",3}})=="INVALID_PARAMETER","parameter out of range accepted");
        require(code("create_fx_envelope",{{"fx","{NO}"},{"parameter",0}})=="FX_NOT_FOUND","unknown FX accepted");
        std::cout<<"Envelope creation checks passed\n";return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
