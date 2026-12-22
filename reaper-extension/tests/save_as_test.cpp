#include "bridge.hpp"
#define REAPERAPI_IMPLEMENT
#include "adapter.hpp"
#include <cstring>
#include <iostream>

std::filesystem::path base;
std::string current,other;
std::string host_mode="save";
int saves=0;

void require(bool condition,const std::string& message){if(!condition)throw std::runtime_error(message);}
std::string read(const std::filesystem::path& path){
    std::ifstream file(path,std::ios::binary);
    return {std::istreambuf_iterator<char>(file),std::istreambuf_iterator<char>()};
}
int main(){
    using namespace rmcp;
    base=std::filesystem::temp_directory_path()/("rmcp-saveas-test-"+std::to_string(GetCurrentProcessId()));
    std::filesystem::create_directories(base/"folder.rpp");
    EnumProjects=[](int i,char* out,int size)->ReaProject*{
        const std::string* path=i==0||i==-1?&current:i==1?&other:nullptr;
        if(!path)return nullptr;
        if(out && size>static_cast<int>(path->size()))std::strcpy(out,path->c_str());
        return reinterpret_cast<ReaProject*>(static_cast<uintptr_t>(i==1?2:1));};
    IsProjectDirty=[](ReaProject*){return 0;};
    Main_SaveProjectEx=[](ReaProject* proj,const char* path,int options){
        require(proj==reinterpret_cast<ReaProject*>(1) && options==8,"wrong save arguments");++saves;
        if(host_mode=="nothing")return;
        std::ofstream(std::filesystem::u8path(path),std::ios::binary)<<
            (host_mode=="garbage"?"not a project":"<REAPER_PROJECT 0.1 \"7.80\"\n>\n");
        if(host_mode!="detached")current=path;};
    refresh_projects();add_project_operations();
    const auto id=project_ids.at(reinterpret_cast<ReaProject*>(1));
    try{
        auto call=[&](const std::string& path,bool overwrite=false){
            return dispatch("project.save_as",json{{"project_id",id},{"confirm",true},
                {"path",path},{"overwrite",overwrite}},"confirm-destructive");};
        auto fails=[&](const std::string& path,const std::string& code,bool invokes=false,bool overwrite=false){
            const int before=saves;std::string actual="accepted";
            try{call(path,overwrite);}catch(const Error& e){actual=e.code;}
            require(actual==code,path+": expected "+code+", got "+actual);
            require(saves==before+(invokes?1:0),path+": unexpected host call");};
        // An unsaved project can use Save As; accents survive.
        const auto first=base/std::filesystem::u8path("Can\xC3\xA7\xC3\xA3o.rpp");
        auto result=call(first.u8string());
        require(result.at("saved")==true && result.at("overwritten")==false && !result.at("dirty"),"bad result");
        require(read(first).rfind("<REAPER_PROJECT ",0)==0,"file missing");
        fails(first.u8string(),"SAME_PROJECT_FILE");
        fails(first.u8string(),"SAME_PROJECT_FILE",false,true);
        const auto existing=base/"existing.rpp";
        std::ofstream(existing)<<"do not overwrite";
        fails(existing.u8string(),"OUTPUT_EXISTS");
        fails((base/"EXISTING.RPP").u8string(),"OUTPUT_EXISTS");
        require(read(existing)=="do not overwrite","existing file changed");
        std::filesystem::last_write_time(existing,std::filesystem::last_write_time(existing)-std::chrono::hours(1));
        host_mode="nothing";fails(existing.u8string(),"SAVE_FAILED",true,true);
        host_mode="save";
        require(call(existing.u8string(),true).at("overwritten")==true,"overwrite not reported");
        other=(base/"open.rpp").u8string();
        std::ofstream(base/"open.rpp")<<"other tab";
        fails(other,"PROJECT_FILE_IN_USE",false,true);
        fails((base/"folder.rpp").u8string(),"INVALID_PATH",false,true);
        fails((base/"missing"/"a.rpp").u8string(),"DIRECTORY_NOT_FOUND");
        fails("relative.rpp","INVALID_PATH");
        fails("C:relative.rpp","INVALID_PATH");
        fails("\\\\server\\share\\a.rpp","INVALID_PATH");
        fails("//server/share/a.rpp","INVALID_PATH");
        fails("\\\\?\\C:\\a.rpp","INVALID_PATH");
        for(const auto* name:{"a.wav","a","a.rpp.","a.rpp ","a.txt:b.rpp","NUL.rpp","com1.rpp","a?.rpp","a\n.rpp"})
            fails(base.u8string()+"\\"+name,"INVALID_PATH");
        host_mode="nothing";fails((base/"none.rpp").u8string(),"SAVE_FAILED",true);
        host_mode="garbage";fails((base/"garbage.rpp").u8string(),"SAVE_FAILED",true);
        host_mode="detached";fails((base/"detached.rpp").u8string(),"SAVE_INCOMPLETE",true);
        for(const auto* policy:{"read-only","confirm-destructive"}){
            std::string code;
            try{dispatch("project.save_as",json{{"project_id",id},{"path",(base/"x.rpp").u8string()}},policy);}
            catch(const Error& e){code=e.code;}
            require(code==(std::string(policy)=="read-only"?"PERMISSION_DENIED":"CONFIRMATION_REQUIRED"),"policy bypass");
        }
        std::filesystem::remove_all(base);std::cout<<"Save As policy checks passed\n";return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';std::filesystem::remove_all(base);return 1;}
}
