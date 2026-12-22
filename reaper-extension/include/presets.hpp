#pragma once
#include "fx.hpp"
namespace rmcp {
// Accepts only a file REAPER itself would list, addressed relative to its resource folder.
inline std::filesystem::path resource_file(const char* folder,const std::string& name,const std::string& extension) {
    const auto relative=std::filesystem::u8path(name);
    if(relative.empty() || relative.has_root_path())
        throw Error("INVALID_PATH","Use a relative name from reaper_list_resource_presets");
    for(const auto& part:relative)if(part==".." || part==".")throw Error("INVALID_PATH","Relative segments are not allowed");
    require_plain_filename(relative);
    if(!has_extension(relative,extension))throw Error("INVALID_PATH","Expected a "+extension+" file");
    std::error_code ec;
    const auto root=std::filesystem::canonical(std::filesystem::u8path(GetResourcePath())/folder,ec);
    if(ec)throw Error("FILE_NOT_FOUND","This REAPER has no such resource folder");
    const auto path=std::filesystem::canonical(root/relative,ec);
    if(ec || !std::filesystem::is_regular_file(path))throw Error("FILE_NOT_FOUND","File not found; list the resource presets again");
    // Links must not lead outside the resource folder.
    const auto inside=path.lexically_relative(root);
    if(inside.empty() || *inside.begin()=="..")throw Error("INVALID_PATH","The file resolves outside the resource folder");
    return path;
}
inline json preset_info(MediaTrack* t,int fx) {
    char name[4096]{};const bool matches=TrackFX_GetPreset(t,fx,name,sizeof(name));
    int count=0;const int index=TrackFX_GetPresetIndex(t,fx,&count);
    return {{"name",name},{"index",index>=0?json(index):json(nullptr)},{"total",count},{"unmodified",matches}};
}
// REAPER stores user presets in an INI file: one [PresetN] section with a Name key each.
inline json user_preset_names(const std::filesystem::path& path) {
    json names=json::array();bool truncated=false;
    std::ifstream file(path,std::ios::binary);std::string line;bool preset=false;size_t read=0;
    while(std::getline(file,line)) {
        read+=line.size();
        if(names.size()>=2000 || read>256u*1024*1024){truncated=true;break;}
        while(!line.empty() && (line.back()=='\r' || line.back()==' '))line.pop_back();
        if(!line.empty() && line[0]=='[')preset=line.rfind("[Preset",0)==0;
        else if(preset && line.rfind("Name=",0)==0 && line.size()>5){names.push_back(line.substr(5));preset=false;}
    }
    return {{"names",names},{"truncated",truncated}};
}
inline json list_fx_presets(const json& p) {
    auto* t=track(project(p),text(p,"track",1024));const int fx=fx_index(t,text(p,"fx",128));
    char path[32768]{};TrackFX_GetUserPresetFilename(t,fx,path,sizeof(path));
    auto user=path[0]?user_preset_names(std::filesystem::u8path(path)):json{{"names",json::array()},{"truncated",false}};
    return {{"current",preset_info(t,fx)},{"user_presets",user.at("names")},{"truncated",user.at("truncated")}};
}
inline json set_fx_preset(const json& p) {
    auto* t=track(project(p),text(p,"track",1024));const int fx=fx_index(t,text(p,"fx",128));
    const bool by_name=p.contains("name") && !p.at("name").is_null(),by_index=p.contains("index") && !p.at("index").is_null();
    if(by_name==by_index)throw Error("INVALID_PARAMETER","Give a preset name or an index, not both");
    bool ok=false;
    if(by_name) {
        const auto name=text(p,"name",1024);
        // The host also treats a full path as a preset file; that would bypass path checks.
        if(name.find_first_of("/\\")!=std::string::npos && std::filesystem::u8path(name).has_root_path())
            throw Error("INVALID_PARAMETER","Preset files by path are not supported; use a preset name");
        ok=TrackFX_SetPreset(t,fx,name.c_str());
    } else {
        int count=0;TrackFX_GetPresetIndex(t,fx,&count);
        if(count<1)throw Error("PRESET_NOT_FOUND","This FX exposes no presets to REAPER");
        ok=TrackFX_SetPresetByIndex(t,fx,integer(p,"index",0,count-1));
    }
    if(!ok)throw Error("PRESET_NOT_FOUND","REAPER did not apply this preset; list the presets again");
    auto result=fx_info(t,fx);result["preset"]=preset_info(t,fx);return result;
}
inline json add_fx_chain(const json& p) {
    auto* t=track(project(p),text(p,"track",1024));const auto name=text(p,"chain",4096);
    resource_file("FXChains",name,".rfxchain");
    std::set<std::string> before;
    for(int i=0;i<TrackFX_GetCount(t);++i)before.insert(guid_string(TrackFX_GetFXGUID(t,i)));
    TrackFX_AddByName(t,std::filesystem::u8path(name).make_preferred().u8string().c_str(),false,-1);
    json added=json::array();
    for(int i=0;i<TrackFX_GetCount(t);++i)if(!before.count(guid_string(TrackFX_GetFXGUID(t,i))))added.push_back(fx_info(t,i));
    if(added.empty())throw Error("EDIT_FAILED","REAPER did not add the FX chain");
    return {{"added",added}};
}
inline json insert_track_template(const json& p) {
    auto* proj=project(p);const auto path=resource_file("TrackTemplates",text(p,"template",4096),".rtracktemplate");
    std::set<std::string> before;
    for(int i=0;i<CountTracks(proj);++i)before.insert(track_guid(GetTrack(proj,i)));
    {VisibleProject visible(proj);Main_openProject(path.u8string().c_str());}
    json added=json::array();
    for(int i=0;i<CountTracks(proj);++i) {
        auto* t=GetTrack(proj,i);if(before.count(track_guid(t)))continue;
        auto info=track_info(t);info["fx"]=json::array();
        for(int fx=0;fx<TrackFX_GetCount(t);++fx)info["fx"].push_back(fx_info(t,fx));
        added.push_back(info);
    }
    if(added.empty())throw Error("EDIT_FAILED","REAPER did not add tracks from this template");
    return {{"tracks",added}};
}
inline void add_preset_operations() {
    operations["fx.presets"]={"read",false,list_fx_presets};
    operations["fx.set_preset"]={"write",true,set_fx_preset};
    operations["fx.add_chain"]={"write",true,add_fx_chain};
    operations["tracks.insert_template"]={"write",true,insert_track_template};
}
}
