#pragma once
#include "takes.hpp"
namespace rmcp {
// Positions are absolute project quarter notes: they follow the tempo map and stay musical.
constexpr double max_quarter=1000000;
inline MediaItem_Take* midi_take(const json& p,bool editing=false) {
    auto* take=GetActiveTake(item(p,editing));
    if(!take || !TakeIsMIDI(take))throw Error("NOT_MIDI","The active take of this item is not MIDI");
    return take;
}
inline std::string midi_version(MediaItem_Take* take) {
    char hash[256]{};
    if(!MIDI_GetHash(take,false,hash,sizeof(hash)) || !hash[0])throw Error("READ_FAILED","Cannot read the MIDI version");
    return hash;
}
// Event indices shift after any edit, including the user's own edits in the MIDI editor.
inline void check_midi_version(const json& p,MediaItem_Take* take) {
    if(text(p,"expected_midi_version",256)!=midi_version(take))
        throw Error("MIDI_CHANGED","The MIDI changed since it was read; list it again");
}
struct MidiCounts { int notes=0,cc=0,other=0; };
// REAPER's own quarter-note conversions for takes use the tempo map of the visible
// project, whatever project the take belongs to. Its time conversions do not.
inline double take_quarter(ReaProject* proj,MediaItem_Take* take,double ppq) {
    return TimeMap2_timeToQN(proj,MIDI_GetProjTimeFromPPQPos(take,ppq));
}
// MIDI positions are whole ticks; rounding keeps floating-point noise from losing one.
inline double take_ppq(ReaProject* proj,MediaItem_Take* take,double quarter) {
    return std::round(MIDI_GetPPQPosFromProjTime(take,TimeMap2_QNToTime(proj,quarter)));
}
// Sources with few ticks per quarter could otherwise turn a short note into nothing.
inline double note_end(ReaProject* proj,MediaItem_Take* take,double start_ppq,double quarter) {
    return std::max(start_ppq+1,take_ppq(proj,take,quarter));
}
inline MidiCounts midi_counts(MediaItem_Take* take) {
    MidiCounts n;MIDI_CountEvts(take,&n.notes,&n.cc,&n.other);return n;
}
inline std::string pitch_name(int pitch) {
    static const char* names[]={"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
    return names[pitch%12]+std::to_string(pitch/12-1);
}
// MIDI functions alone do not tell REAPER that the item changed. Without the mark no
// undo point is stored, and Undo would revert whatever came before this edit.
inline void commit_midi(MediaItem* it,MediaItem_Take* take) {
    MIDI_Sort(take);MarkTrackItemsDirty(GetMediaItemTrack(it),it);
}
inline json midi_result(MediaItem_Take* take) {
    const auto n=midi_counts(take);
    return {{"note_count",n.notes},{"cc_count",n.cc},{"midi_version",midi_version(take)}};
}
// The item's bounds in quarters. Events outside would exist without ever being heard.
struct ItemRange {
    double start,end;
    explicit ItemRange(const json& p) {
        auto* proj=project(p);auto* it=item(p);const double at=GetMediaItemInfo_Value(it,"D_POSITION");
        start=TimeMap2_timeToQN(proj,at);end=TimeMap2_timeToQN(proj,at+GetMediaItemInfo_Value(it,"D_LENGTH"));
    }
    void require(double from,double to) const {
        if(from<start-1e-6 || to>end+1e-6)
            throw Error("OUTSIDE_ITEM","Events must lie inside the item, from quarter "+std::to_string(start)+" to "+std::to_string(end));
    }
};
inline const json& event_list(const json& p,const char* key,size_t maximum) {
    if(!p.contains(key) || !p.at(key).is_array() || p.at(key).empty() || p.at(key).size()>maximum)
        throw Error("INVALID_PARAMETER",std::string(key)+" must be a list of 1 to "+std::to_string(maximum)+" entries");
    return p.at(key);
}
inline json create_midi_item(const json& p) {
    auto* proj=project(p);auto* t=track(proj,text(p,"track",1024));
    const double start=number(p,"start_quarter",0,max_quarter),end=number(p,"end_quarter",0,max_quarter);
    if(end<=start)throw Error("INVALID_PARAMETER","end_quarter must follow start_quarter");
    std::string name=p.contains("name") && !p.at("name").is_null()?text(p,"name",1024):"";
    auto* it=CreateNewMIDIItemInProj(t,TimeMap2_QNToTime(proj,start),TimeMap2_QNToTime(proj,end),nullptr);
    if(!it)throw Error("EDIT_FAILED","REAPER did not create the MIDI item");
    auto* take=GetActiveTake(it);
    if(!take || !TakeIsMIDI(take))throw Error("EDIT_FAILED","The new item has no MIDI take; inspect or Undo");
    if(!name.empty() && !GetSetMediaItemTakeInfo_String(take,"P_NAME",name.data(),true))
        throw Error("EDIT_FAILED","Item created but naming failed; use Undo");
    MarkTrackItemsDirty(t,it); // For Undo, as in commit_midi.
    auto result=item_info(it);result["take"]=take_info(take);
    result["start_quarter"]=start;result["end_quarter"]=end;result["midi_version"]=midi_version(take);
    return result;
}
inline json note_info(ReaProject* proj,MediaItem_Take* take,int index) {
    bool selected=false,muted=false;double from=0,to=0;int channel=0,pitch=0,velocity=0;
    if(!MIDI_GetNote(take,index,&selected,&muted,&from,&to,&channel,&pitch,&velocity))
        throw Error("READ_FAILED","MIDI note unavailable");
    const double start=take_quarter(proj,take,from),end=take_quarter(proj,take,to);
    return {{"index",index},{"pitch",pitch},{"name",pitch_name(pitch)},{"velocity",velocity},{"channel",channel+1},
        {"start_quarter",start},{"length_quarters",end-start},
        {"start_seconds",TimeMap2_QNToTime(proj,start)},{"muted",muted}};
}
inline json list_midi_notes(const json& p) {
    auto* take=midi_take(p);auto* proj=project(p);const int count=midi_counts(take).notes;
    const int offset=p.contains("offset")?integer(p,"offset",0,10000000):0;
    const int limit=p.contains("limit")?integer(p,"limit",1,1000):200;json notes=json::array();
    for(int i=offset;i<std::min(count,offset+limit);++i)notes.push_back(note_info(proj,take,i));
    const ItemRange range(p);
    return {{"notes",notes},{"total",count},{"offset",offset},{"midi_version",midi_version(take)},
        {"item_start_quarter",range.start},{"item_end_quarter",range.end}};
}
inline json add_midi_notes(const json& p) {
    auto* take=midi_take(p,true);const ItemRange range(p);const auto& notes=event_list(p,"notes",1000);
    struct Note { double start,end; int pitch,velocity,channel; };
    std::vector<Note> valid; // Validate everything first, so a bad entry changes nothing.
    for(const auto& n:notes) {
        if(!n.is_object())throw Error("INVALID_PARAMETER","Each note must be an object");
        const double start=number(n,"start_quarter",0,max_quarter),length=number(n,"length_quarters",1.0/256,max_quarter);
        range.require(start,start+length);
        valid.push_back({start,start+length,integer(n,"pitch",0,127),n.contains("velocity")?integer(n,"velocity",1,127):96,
            n.contains("channel")?integer(n,"channel",1,16):1});
    }
    auto* proj=project(p);const int before=midi_counts(take).notes;const bool no_sort=true;bool ok=true;
    for(const auto& n:valid) {
        const double from=take_ppq(proj,take,n.start);
        ok=MIDI_InsertNote(take,false,false,from,note_end(proj,take,from,n.end),n.channel-1,n.pitch,n.velocity,&no_sort) && ok;
    }
    commit_midi(item(p),take);
    auto result=midi_result(take);const int added=result.at("note_count").get<int>()-before;
    if(!ok || added!=static_cast<int>(valid.size()))throw Error("EDIT_FAILED","REAPER did not add every note; inspect or Undo");
    result["added"]=added;return result;
}
inline json update_midi_note(const json& p) {
    auto* take=midi_take(p,true);check_midi_version(p,take);
    const int index=integer(p,"note_index",0,midi_counts(take).notes-1);
    auto given=[&](const char* key){return p.contains(key) && !p.at(key).is_null();};
    if(!given("pitch") && !given("velocity") && !given("start_quarter") && !given("length_quarters"))
        throw Error("INVALID_PARAMETER","Give at least one property to change");
    const auto old=note_info(project(p),take,index);
    const int pitch=given("pitch")?integer(p,"pitch",0,127):-1,velocity=given("velocity")?integer(p,"velocity",1,127):-1;
    const bool moved=given("start_quarter") || given("length_quarters");double from=0,to=0;
    if(moved) {
        const double start=given("start_quarter")?number(p,"start_quarter",0,max_quarter):old.at("start_quarter").get<double>();
        const double end=start+(given("length_quarters")?number(p,"length_quarters",1.0/256,max_quarter):old.at("length_quarters").get<double>());
        ItemRange(p).require(start,end);
        from=take_ppq(project(p),take,start);to=note_end(project(p),take,from,end);
    }
    const bool no_sort=true;
    const bool ok=MIDI_SetNote(take,index,nullptr,nullptr,moved?&from:nullptr,moved?&to:nullptr,nullptr,
        pitch<0?nullptr:&pitch,velocity<0?nullptr:&velocity,&no_sort);
    commit_midi(item(p),take);
    if(!ok)throw Error("EDIT_FAILED","REAPER did not change the note; inspect or Undo");
    auto result=midi_result(take);result["reread_required"]=true;return result;
}
// Highest first, so the remaining indices stay valid.
inline json delete_midi_events(const json& p,bool notes) {
    auto* take=midi_take(p,true);check_midi_version(p,take);
    const auto counts=midi_counts(take);const int count=notes?counts.notes:counts.cc;
    std::set<int> indices;
    for(const auto& value:event_list(p,"indices",1000))indices.insert(integer(json{{"index",value}},"index",0,count-1));
    for(auto it=indices.rbegin();it!=indices.rend();++it)
        if(!(notes?MIDI_DeleteNote(take,*it):MIDI_DeleteCC(take,*it)))
            throw Error("EDIT_FAILED","REAPER did not delete every event; inspect or Undo");
    commit_midi(item(p),take);
    auto result=midi_result(take);result["deleted"]=indices.size();result["reread_required"]=true;return result;
}
inline json list_midi_cc(const json& p) {
    auto* take=midi_take(p);auto* proj=project(p);const int count=midi_counts(take).cc;
    const int offset=p.contains("offset")?integer(p,"offset",0,10000000):0;
    const int limit=p.contains("limit")?integer(p,"limit",1,1000):200;json events=json::array();
    for(int i=offset;i<std::min(count,offset+limit);++i) {
        bool selected=false,muted=false;double at=0;int message=0,channel=0,data1=0,data2=0;
        if(!MIDI_GetCC(take,i,&selected,&muted,&at,&message,&channel,&data1,&data2))throw Error("READ_FAILED","MIDI event unavailable");
        const double quarter=take_quarter(proj,take,at);
        const char* kind=message==0xB0?"cc":message==0xE0?"pitch_bend":message==0xC0?"program":message==0xD0?"channel_pressure":
            message==0xA0?"poly_pressure":"other";
        events.push_back({{"index",i},{"kind",kind},{"controller",message==0xB0?json(data1):json(nullptr)},
            {"value",message==0xE0?data1+(data2<<7):message==0xC0 || message==0xD0?data1:data2},{"channel",channel+1},
            {"position_quarter",quarter},{"position_seconds",TimeMap2_QNToTime(proj,quarter)},{"muted",muted}});
    }
    return {{"events",events},{"total",count},{"offset",offset},{"midi_version",midi_version(take)}};
}
inline json add_midi_cc(const json& p) {
    auto* take=midi_take(p,true);const ItemRange range(p);const auto& events=event_list(p,"events",1000);
    struct Event { double at; int controller,value,channel; };
    std::vector<Event> valid;
    for(const auto& e:events) {
        if(!e.is_object())throw Error("INVALID_PARAMETER","Each event must be an object");
        const double at=number(e,"position_quarter",0,max_quarter);range.require(at,at);
        valid.push_back({at,integer(e,"controller",0,127),integer(e,"value",0,127),e.contains("channel")?integer(e,"channel",1,16):1});
    }
    auto* proj=project(p);const int before=midi_counts(take).cc;bool ok=true;
    for(const auto& e:valid)ok=MIDI_InsertCC(take,false,false,take_ppq(proj,take,e.at),0xB0,e.channel-1,e.controller,e.value) && ok;
    commit_midi(item(p),take);
    auto result=midi_result(take);const int added=result.at("cc_count").get<int>()-before;
    if(!ok || added!=static_cast<int>(valid.size()))throw Error("EDIT_FAILED","REAPER did not add every event; inspect or Undo");
    result["added"]=added;return result;
}
inline json musical_position(const json& p) {
    auto* proj=project(p);
    const bool seconds=p.contains("position_seconds") && !p.at("position_seconds").is_null();
    const bool quarter=p.contains("position_quarter") && !p.at("position_quarter").is_null();
    if(seconds==quarter)throw Error("INVALID_PARAMETER","Give position_seconds or position_quarter, not both");
    const double time=seconds?number(p,"position_seconds",0,8640000):TimeMap2_QNToTime(proj,number(p,"position_quarter",0,max_quarter));
    const double at=quarter?p.at("position_quarter").get<double>():TimeMap2_timeToQN(proj,time);
    // Just past the position, so floating-point noise on a bar line does not select the previous bar.
    double bar_start=0,bar_end=0;const int bar=TimeMap_QNToMeasures(proj,at+1e-7,&bar_start,&bar_end);
    int numerator=0,denominator=0;double tempo=0;TimeMap_GetTimeSigAtTime(proj,time+1e-7,&numerator,&denominator,&tempo);
    return {{"position_seconds",time},{"position_quarter",at},{"tempo_bpm",tempo},
        {"time_signature",{{"numerator",numerator},{"denominator",denominator}}},
        {"measure",bar},{"measure_start_quarter",bar_start},{"measure_end_quarter",bar_end}};
}
inline void add_midi_operations() {
    operations["midi.position"]={"read",false,musical_position};
    operations["midi.create_item"]={"write",true,create_midi_item};
    operations["midi.notes"]={"read",false,list_midi_notes};
    operations["midi.add_notes"]={"write",true,add_midi_notes};
    operations["midi.update_note"]={"write",true,update_midi_note};
    operations["midi.delete_notes"]={"destructive",true,[](const json& p){return delete_midi_events(p,true);}};
    operations["midi.cc"]={"read",false,list_midi_cc};
    operations["midi.add_cc"]={"write",true,add_midi_cc};
    operations["midi.delete_cc"]={"destructive",true,[](const json& p){return delete_midi_events(p,false);}};
}
}
