#include "bridge.hpp"
#define REAPERAPI_IMPLEMENT
#include "midi.hpp"
#include <cstring>
#include <iostream>
#include <memory>

// Fake host: 120 BPM in 4/4, 960 ticks per quarter, tick 0 at the item start.
struct FakeNote{double from,to;int channel,pitch,velocity;};
struct FakeCC{double at;int message,channel,data1,data2;};
struct FakeItem{std::string guid;double start,length;bool midi=true,locked=false;std::string name;std::vector<FakeNote> notes;std::vector<FakeCC> cc;};
std::vector<std::unique_ptr<FakeItem>> media;
int dirty=0,sorts=0,undo_blocks=0,refuse_after=-1;
FakeItem* fake(MediaItem* p){return reinterpret_cast<FakeItem*>(p);}
FakeItem* fake(MediaItem_Take* p){return reinterpret_cast<FakeItem*>(p);}
void require(bool condition,const std::string& message){if(!condition)throw std::runtime_error(message);}
int main(){
    using namespace rmcp;
    media.push_back(std::make_unique<FakeItem>(FakeItem{"{AUDIO}",0,10,false}));
    EnumProjects=[](int i,char*,int)->ReaProject*{return i==0||i==-1?reinterpret_cast<ReaProject*>(1):nullptr;};
    CountTracks=[](ReaProject*){return 1;};GetTrack=[](ReaProject*,int){return reinterpret_cast<MediaTrack*>(1);};
    GetTrackName=[](MediaTrack*,char* out,int){std::strcpy(out,"Piano");return true;};
    GetSetMediaTrackInfo_String=[](MediaTrack*,const char*,char* out,bool){std::strcpy(out,"{TRACK}");return true;};
    CountMediaItems=[](ReaProject*){return static_cast<int>(media.size());};
    GetMediaItem=[](ReaProject*,int i){return reinterpret_cast<MediaItem*>(media[i].get());};
    GetMediaItemTrack=[](MediaItem*){return reinterpret_cast<MediaTrack*>(1);};
    GetSetMediaItemInfo_String=[](MediaItem* p,const char*,char* out,bool){std::strcpy(out,fake(p)->guid.c_str());return true;};
    GetMediaItemInfo_Value=[](MediaItem* p,const char* key){const std::string k=key;
        return k=="D_POSITION"?fake(p)->start:k=="D_LENGTH"?fake(p)->length:k=="C_LOCK"?(fake(p)->locked?1.0:0.0):k=="D_VOL"?1.0:0.0;};
    GetActiveTake=[](MediaItem* p){return reinterpret_cast<MediaItem_Take*>(p);};
    TakeIsMIDI=[](MediaItem_Take* p){return fake(p)->midi;};
    GetTakeName=[](MediaItem_Take* p)->const char*{return fake(p)->name.c_str();};
    GetMediaItemTakeInfo_Value=[](MediaItem_Take*,const char*){return 1.0;};
    GetSetMediaItemTakeInfo_String=[](MediaItem_Take* p,const char* key,char* value,bool set){
        if(set)fake(p)->name=value;else std::strcpy(value,std::string(key)=="GUID"?"{TAKE}":fake(p)->name.c_str());return true;};
    CreateNewMIDIItemInProj=[](MediaTrack*,double start,double end,const bool* qn)->MediaItem*{
        require(!qn,"expected seconds");media.push_back(std::make_unique<FakeItem>(FakeItem{"{NEW}",start,end-start}));
        return reinterpret_cast<MediaItem*>(media.back().get());};
    TimeMap2_QNToTime=[](ReaProject*,double qn){return qn/2;};TimeMap2_timeToQN=[](ReaProject*,double t){return t*2;};
    TimeMap_QNToMeasures=[](ReaProject*,double qn,double* from,double* to){const int bar=static_cast<int>(qn/4);*from=bar*4;*to=bar*4+4;return bar+1;};
    TimeMap_GetTimeSigAtTime=[](ReaProject*,double,int* n,int* d,double* bpm){*n=4;*d=4;*bpm=120;};
    MIDI_GetPPQPosFromProjTime=[](MediaItem_Take* p,double t){return (t-fake(p)->start)*1920-1e-9;};
    MIDI_GetProjTimeFromPPQPos=[](MediaItem_Take* p,double ppq){
        require(ppq==std::floor(ppq),"a position lost its whole tick");return ppq/1920+fake(p)->start;};
    MIDI_CountEvts=[](MediaItem_Take* p,int* notes,int* cc,int* other){*notes=static_cast<int>(fake(p)->notes.size());*cc=static_cast<int>(fake(p)->cc.size());*other=0;return *notes+*cc;};
    MIDI_GetHash=[](MediaItem_Take* p,bool notes_only,char* out,int){
        require(!notes_only,"hash must cover every event");std::string value;
        for(const auto& n:fake(p)->notes)value+=std::to_string(n.from)+std::to_string(n.to)+std::to_string(n.pitch)+","+std::to_string(n.velocity)+";";
        for(const auto& c:fake(p)->cc)value+=std::to_string(c.at)+std::to_string(c.data1)+","+std::to_string(c.data2)+";";
        std::strcpy(out,std::to_string(std::hash<std::string>{}(value)).c_str());return true;};
    MIDI_InsertNote=[](MediaItem_Take* p,bool,bool,double from,double to,int channel,int pitch,int velocity,const bool* no_sort){
        require(no_sort && *no_sort,"bulk insert must defer sorting");
        if(refuse_after==0)return false;if(refuse_after>0)--refuse_after;
        fake(p)->notes.push_back({from,to,channel,pitch,velocity});return true;};
    MIDI_GetNote=[](MediaItem_Take* p,int i,bool* s,bool* m,double* from,double* to,int* channel,int* pitch,int* velocity){
        const auto& n=fake(p)->notes.at(i);*s=*m=false;*from=n.from;*to=n.to;*channel=n.channel;*pitch=n.pitch;*velocity=n.velocity;return true;};
    MIDI_SetNote=[](MediaItem_Take* p,int i,const bool*,const bool*,const double* from,const double* to,const int*,const int* pitch,const int* velocity,const bool*){
        auto& n=fake(p)->notes.at(i);if(from)n.from=*from;if(to)n.to=*to;if(pitch)n.pitch=*pitch;if(velocity)n.velocity=*velocity;return true;};
    MIDI_DeleteNote=[](MediaItem_Take* p,int i){auto& n=fake(p)->notes;n.erase(n.begin()+i);return true;};
    MIDI_InsertCC=[](MediaItem_Take* p,bool,bool,double at,int message,int channel,int a,int b){fake(p)->cc.push_back({at,message,channel,a,b});return true;};
    MIDI_GetCC=[](MediaItem_Take* p,int i,bool* s,bool* m,double* at,int* message,int* channel,int* a,int* b){
        const auto& c=fake(p)->cc.at(i);*s=*m=false;*at=c.at;*message=c.message;*channel=c.channel;*a=c.data1;*b=c.data2;return true;};
    MIDI_DeleteCC=[](MediaItem_Take* p,int i){auto& c=fake(p)->cc;c.erase(c.begin()+i);return true;};
    MarkTrackItemsDirty=[](MediaTrack* t,MediaItem* it){require(t && it,"nothing marked");++dirty;};
    MIDI_Sort=[](MediaItem_Take* p){++sorts;auto& n=fake(p)->notes;std::stable_sort(n.begin(),n.end(),[](const FakeNote& a,const FakeNote& b){return a.from<b.from;});};
    Undo_BeginBlock2=[](ReaProject*){++undo_blocks;};Undo_EndBlock2=[](ReaProject*,const char*,int){};UpdateArrange=[](){};
    refresh_projects();add_midi_operations();
    const auto id=project_ids.begin()->second;
    try{
        auto call=[&](const std::string& method,json args,const char* policy="confirm-destructive"){
            args["project_id"]=id;if(!args.contains("item"))args["item"]="{NEW}";return dispatch("midi."+method,args,policy);};
        auto code=[&](const std::string& method,const json& args,const char* policy="confirm-destructive"){
            try{call(method,args,policy);return std::string("accepted");}catch(const Error& e){return e.code;}};
        auto at=call("position",{{"position_quarter",5.0}});
        require(at.at("position_seconds")==2.5 && at.at("tempo_bpm")==120.0 && at.at("measure")==2 && at.at("measure_start_quarter")==4.0,"wrong musical position");
        require(call("position",{{"position_seconds",2.0}}).at("measure")==2,"bar line assigned to the previous bar");
        require(code("position",json::object())=="INVALID_PARAMETER" && code("position",{{"position_seconds",1},{"position_quarter",1}})=="INVALID_PARAMETER","ambiguous position accepted");

        require(code("create_item",{{"track","Piano"},{"start_quarter",4},{"end_quarter",4}})=="INVALID_PARAMETER","empty item accepted");
        auto created=call("create_item",{{"track","Piano"},{"start_quarter",4},{"end_quarter",12},{"name","Id\xC3\xA9ia"}});
        require(created.at("guid")=="{NEW}" && created.at("position_seconds")==2.0 && created.at("length_seconds")==4.0,"wrong item");
        require(created.at("take").at("is_midi")==true && created.at("take").at("name")=="Id\xC3\xA9ia","wrong take");

        auto& it=*media.back();
        auto note=[](double start,double length,int pitch){return json{{"start_quarter",start},{"length_quarters",length},{"pitch",pitch}};};
        // One bad entry must leave the item untouched.
        for(const auto& bad:{note(3,1,60),note(11.5,1,60)})
            require(code("add_notes",{{"notes",{note(4,1,60),bad}}})=="OUTSIDE_ITEM" && it.notes.empty(),"note outside the item accepted");
        for(const auto& bad:{note(4,1,128),note(4,0,60),note(4,1,-1),json(5),json{{"pitch",60}}})
            require(code("add_notes",{{"notes",{note(4,1,60),bad}}})=="INVALID_PARAMETER" && it.notes.empty(),"invalid note accepted");
        require(code("add_notes",{{"notes",json::array()}})=="INVALID_PARAMETER","empty list accepted");
        auto high=note(8,4,67);high["velocity"]=50;high["channel"]=16;
        auto added=call("add_notes",{{"notes",{high,note(4,1,60),note(4,1,64)}}});
        require(added.at("added")==3 && added.at("note_count")==3 && sorts==1,"notes not added in one batch");
        auto list=call("notes",json::object(),"read-only");
        const auto first=list.at("notes").at(0),last=list.at("notes").at(2);
        require(first.at("start_quarter")==4.0 && first.at("start_seconds")==2.0 && first.at("velocity")==96 && first.at("channel")==1 && first.at("name")=="C4","wrong first note");
        require(last.at("pitch")==67 && last.at("length_quarters")==4.0 && last.at("velocity")==50 && last.at("channel")==16,"wrong last note");
        require(list.at("item_start_quarter")==4.0 && list.at("item_end_quarter")==12.0,"wrong bounds");
        require(call("notes",{{"offset",2},{"limit",1}}).at("notes").size()==1,"pagination failed");

        const auto version=list.at("midi_version");
        auto changed=call("update_note",{{"note_index",0},{"expected_midi_version",version},{"pitch",62},{"start_quarter",nullptr},{"length_quarters",2}});
        require(it.notes[0].pitch==62 && it.notes[0].from==0 && it.notes[0].to==1920 && it.notes[0].velocity==96,"note not updated");
        require(changed.at("midi_version")!=version,"version did not change");
        require(code("update_note",{{"note_index",0},{"expected_midi_version",version},{"pitch",70}})=="MIDI_CHANGED" && it.notes[0].pitch==62,"stale index accepted");
        const auto fresh=changed.at("midi_version");
        require(code("update_note",{{"note_index",3},{"expected_midi_version",fresh},{"pitch",70}})=="INVALID_PARAMETER","index out of range accepted");
        require(code("update_note",{{"note_index",0},{"expected_midi_version",fresh}})=="INVALID_PARAMETER","empty update accepted");
        require(code("update_note",{{"note_index",0},{"expected_midi_version",fresh},{"start_quarter",11}})=="OUTSIDE_ITEM","moved outside the item");

        json erase={{"indices",json::array({0,2,0})},{"expected_midi_version",fresh}};
        require(code("delete_notes",erase)=="CONFIRMATION_REQUIRED" && it.notes.size()==3,"deleted without approval");
        erase["confirm"]=true;erase["indices"]=json::array({0,3});
        require(code("delete_notes",erase)=="INVALID_PARAMETER" && it.notes.size()==3,"partial deletion");
        erase["indices"]=json::array({0,2,0});
        require(call("delete_notes",erase).at("deleted")==2 && it.notes.size()==1 && it.notes[0].pitch==64,"wrong notes deleted");

        require(code("add_cc",{{"events",json::array({json{{"controller",64},{"value",127},{"position_quarter",20}}})}})=="OUTSIDE_ITEM","event outside the item accepted");
        call("add_cc",{{"events",json::array({json{{"controller",64},{"value",127},{"position_quarter",4}},json{{"controller",1},{"value",30},{"position_quarter",6},{"channel",2}}})}});
        it.cc.push_back({1920,0xE0,0,0,64});
        auto cc=call("cc",json::object(),"read-only");
        require(cc.at("total")==3 && cc.at("events").at(0).at("controller")==64 && cc.at("events").at(1).at("channel")==2,"wrong control changes");
        require(cc.at("events").at(2).at("kind")=="pitch_bend" && cc.at("events").at(2).at("value")==8192 && cc.at("events").at(2).at("controller").is_null(),"pitch bend misread");
        call("delete_cc",{{"indices",json::array({0})},{"expected_midi_version",cc.at("midi_version")},{"confirm",true}});
        require(it.cc.size()==2 && it.cc[0].data1==1 && it.notes.size()==1,"wrong event deleted");

        refuse_after=1;require(code("add_notes",{{"notes",{note(4,1,60),note(5,1,60)}}})=="EDIT_FAILED","partial insert reported as success");refuse_after=-1;
        require(code("notes",{{"item","{AUDIO}"}})=="NOT_MIDI","audio item accepted");
        it.locked=true;require(code("add_notes",{{"notes",json::array({note(4,1,60)})}})=="ITEM_LOCKED","locked item edited");it.locked=false;
        require(code("add_notes",{{"notes",json::array({note(4,1,60)})}},"read-only")=="PERMISSION_DENIED","policy bypass");
        require(undo_blocks>0 && dirty>0 && dirty==sorts,"an edit was not marked for Undo");
        std::cout<<"MIDI editing checks passed\n";return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
