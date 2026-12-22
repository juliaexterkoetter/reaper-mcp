#pragma once
#include "fx.hpp"
namespace rmcp {
inline std::string envelope_guid(TrackEnvelope* env) {
    char guid[128]{};if(!GetSetEnvelopeInfo_String(env,"GUID",guid,false))throw Error("INVALID_ENVELOPE","Cannot read envelope GUID");return guid;
}
inline TrackEnvelope* envelope(const json& p) {
    auto* t=track(project(p),text(p,"track",1024));auto id=text(p,"envelope",128);
    for(int i=0;i<CountTrackEnvelopes(t);++i){auto* e=GetTrackEnvelope(t,i);if(e && envelope_guid(e)==id)return e;}
    throw Error("ENVELOPE_NOT_FOUND","Envelope not found");
}
// ACTIVE and VISIBLE are the strings "0" or "1"; null means the host did not answer.
inline json envelope_flag(TrackEnvelope* env,const char* key) {
    char value[128]{};
    if(!GetSetEnvelopeInfo_String(env,key,value,false))return nullptr;
    return value[0]=='1';
}
inline json envelope_info(TrackEnvelope* env) {
    char name[4096]{};GetEnvelopeName(env,name,sizeof(name));
    return {{"guid",envelope_guid(env)},{"name",name},{"point_count",CountEnvelopePoints(env)},
        {"scaling_mode",GetEnvelopeScalingMode(env)},
        {"active",envelope_flag(env,"ACTIVE")},{"visible",envelope_flag(env,"VISIBLE")}};
}
inline double point_value(const json& p,TrackEnvelope* env) {
    auto* t=track(project(p),text(p,"track",1024));auto unit=text(p,"unit",32);double value=0;
    if(unit=="db" && (env==GetTrackEnvelopeByChunkName(t,"<VOLENV") || env==GetTrackEnvelopeByChunkName(t,"<VOLENV2"))) {
        if(!p.at("value").is_null())value=std::pow(10.0,number(p,"value",-150,24)/20);
    }else if(unit=="pan_percent" && (env==GetTrackEnvelopeByChunkName(t,"<PANENV") || env==GetTrackEnvelopeByChunkName(t,"<PANENV2"))) {
        value=number(p,"value",-100,100)/100;
    }else throw Error("UNSUPPORTED_ENVELOPE","Point writes support built-in volume (db) and pan (pan_percent) only");
    return ScaleToEnvelopeMode(GetEnvelopeScalingMode(env),value);
}
struct EnvelopeKind { const char* name; const char* chunk; int action; const char* label; };
// Each action is run only if this REAPER reports exactly this description for it.
inline const EnvelopeKind envelope_kinds[]={
    {"volume","<VOLENV2",40406,"track: toggle track volume envelope visible"},
    {"pan","<PANENV2",40407,"track: toggle track pan envelope visible"},
    {"volume_pre_fx","<VOLENV",40408,"track: toggle track pre-fx volume envelope visible"},
    {"pan_pre_fx","<PANENV",40409,"track: toggle track pre-fx pan envelope visible"},
};
// The envelope actions work on selected tracks: select one, then restore the user's selection.
struct OnlyTrackSelected {
    std::vector<std::pair<MediaTrack*,bool>> before;
    OnlyTrackSelected(ReaProject* proj,MediaTrack* target) {
        if(auto* master=GetMasterTrack(proj))before.push_back({master,IsTrackSelected(master)});
        for(int i=0;i<CountTracks(proj);++i)if(auto* t=GetTrack(proj,i))before.push_back({t,IsTrackSelected(t)});
        PreventUIRefresh(1);SetOnlyTrackSelected(target);
    }
    ~OnlyTrackSelected() {
        for(const auto& entry:before)SetTrackSelected(entry.first,entry.second);
        PreventUIRefresh(-1);
    }
    OnlyTrackSelected(const OnlyTrackSelected&)=delete;
    OnlyTrackSelected& operator=(const OnlyTrackSelected&)=delete;
};
inline json ready_envelope(TrackEnvelope* env,bool created) {
    bool activated=false;
    for(const char* key:{"ACTIVE","VISIBLE"}) {
        // Creating an FX envelope alone stores no undo point; writing its flags does.
        const auto flag=envelope_flag(env,key);
        if(flag!=json(false) && !(created && flag==json(true)))continue;
        char on[2]="1";
        if(!GetSetEnvelopeInfo_String(env,key,on,true) || envelope_flag(env,key)!=json(true))
            throw Error("EDIT_FAILED","The envelope exists but could not be activated; inspect or Undo");
        activated=true;
    }
    TrackList_AdjustWindows(false);
    auto result=envelope_info(env);result["created"]=created;result["activated"]=activated && !created;
    return result;
}
inline json create_track_envelope(const json& p) {
    auto* proj=project(p);auto* t=track(proj,text(p,"track",1024));const auto wanted=text(p,"kind",32);
    const EnvelopeKind* kind=nullptr;
    for(const auto& candidate:envelope_kinds)if(wanted==candidate.name)kind=&candidate;
    if(!kind)throw Error("INVALID_PARAMETER","Unknown envelope kind");
    // Never toggle an existing envelope: the action would hide it.
    if(auto* existing=GetTrackEnvelopeByChunkName(t,kind->chunk))return ready_envelope(existing,false);
    const char* label=kbd_getTextFromCmd(kind->action,nullptr);
    if(lowercase(label?label:"")!=kind->label)
        throw Error("UNSUPPORTED_ENVELOPE_ACTION","This REAPER build/language does not expose the verified envelope action");
    {VisibleProject visible(proj);OnlyTrackSelected selection(proj,t);Main_OnCommandEx(kind->action,0,proj);}
    auto* env=GetTrackEnvelopeByChunkName(t,kind->chunk);
    if(!env)throw Error("EDIT_FAILED","REAPER did not create the envelope");
    return ready_envelope(env,true);
}
inline json create_fx_envelope(const json& p) {
    auto* t=track(project(p),text(p,"track",1024));const int fx=fx_index(t,text(p,"fx",128));
    const int parameter=integer(p,"parameter",0,TrackFX_GetNumParams(t,fx)-1);
    const bool existed=GetFXEnvelope(t,fx,parameter,false)!=nullptr;
    auto* env=GetFXEnvelope(t,fx,parameter,true);
    if(!env)throw Error("EDIT_FAILED","REAPER did not create an envelope for this parameter");
    auto result=ready_envelope(env,!existed);
    result["parameter"]=parameter_info(t,fx,parameter);
    return result;
}
inline void check_state(const json& p) {
    if(integer(p,"expected_state_version",0,2147483647)!=GetProjectStateChangeCount(project(p)))
        throw Error("PROJECT_CHANGED","Envelope point indices may have changed; read again");
}
inline void add_automation_operations() {
    operations["automation.list"]={"read",false,[](const json& p){auto* t=track(project(p),text(p,"track",1024));json result=json::array();
        int count=CountTrackEnvelopes(t);if(count>1000)throw Error("RESULT_LIMIT","Track exceeds 1000 envelopes");
        for(int i=0;i<count;++i)result.push_back(envelope_info(GetTrackEnvelope(t,i)));return result;}};
    operations["automation.get"]={"read",false,[](const json& p){auto* e=envelope(p);auto result=envelope_info(e);json points=json::array();
        int count=CountEnvelopePoints(e),offset=p.contains("offset")?integer(p,"offset",0,10000000):0;
        int limit=p.contains("limit")?integer(p,"limit",1,1000):200;
        for(int i=offset;i<std::min(count,offset+limit);++i){double time=0,value=0,tension=0;int shape=0;bool selected=false;
            if(!GetEnvelopePoint(e,i,&time,&value,&shape,&tension,&selected))throw Error("READ_FAILED","Envelope point unavailable");
            points.push_back({{"index",i},{"time_seconds",time},{"native_value",value},{"unscaled_value",ScaleFromEnvelopeMode(GetEnvelopeScalingMode(e),value)},
                {"shape",shape},{"tension",tension},{"selected",selected}});}
        result["points"]=points;result["state_version"]=GetProjectStateChangeCount(project(p));return result;}};
    operations["automation.create_track_envelope"]={"write",true,create_track_envelope};
    operations["automation.create_fx_envelope"]={"write",true,create_fx_envelope};
    for(bool update:{false,true}) {
        operations[update?"automation.update":"automation.create"]={"write",true,[update](const json& p){
            auto* e=envelope(p);double time=number(p,"time_seconds",0,8640000),value=point_value(p,e);
            int shape=p.contains("shape")?integer(p,"shape",0,5):0;double tension=p.contains("tension")?number(p,"tension",-1,1):0;
            bool selected=false,noSort=false,ok=false;
            if(update){check_state(p);int index=integer(p,"point_index",0,CountEnvelopePoints(e)-1);
                ok=SetEnvelopePoint(e,index,&time,&value,&shape,&tension,nullptr,&noSort);
            }else ok=InsertEnvelopePoint(e,time,value,shape,tension,selected,&noSort);
            if(!ok || !Envelope_SortPoints(e))throw Error("EDIT_FAILED","Envelope edit failed; inspect or Undo");
            return json{{"changed",true},{"reread_required",true}};
        }};
    }
    operations["automation.delete"]={"destructive",true,[](const json& p){check_state(p);auto* e=envelope(p);
        int index=integer(p,"point_index",0,CountEnvelopePoints(e)-1);
        if(!DeleteEnvelopePointEx(e,-1,index) || !Envelope_SortPoints(e))throw Error("EDIT_FAILED","Envelope point deletion failed");
        return json{{"deleted",true},{"reread_required",true}};}};
}
}
