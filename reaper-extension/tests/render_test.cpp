#include "bridge.hpp"
#define REAPERAPI_IMPLEMENT
#include "render.hpp"
#include "environment.hpp"
#include <cstring>
#include <functional>
#include <iostream>

std::map<std::string,std::string> strings;
std::filesystem::path base;
std::string target_mode="plain",fail_set;
bool create_output=true,fail_action=false;
int render_calls=0,sequence=0;
double sample_rate=0,original_rate=0;
std::function<void()> during_action;
bool host_rendering=true;
HWND dialog(bool cancel){
    HWND window=CreateWindowExW(0,L"#32770",L"Render",WS_POPUP|WS_VISIBLE,0,0,200,100,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(window && cancel)CreateWindowExW(0,L"BUTTON",L"Cancel",WS_CHILD|WS_VISIBLE,0,0,50,20,window,reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDCANCEL)),GetModuleHandleW(nullptr),nullptr);
    return window;
}

HWND question(bool with_cancel=false){
    HWND window=dialog(with_cancel);
    for(int id:{IDYES,IDNO})CreateWindowExW(0,L"BUTTON",L"",WS_CHILD|WS_VISIBLE,0,0,50,20,window,reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),GetModuleHandleW(nullptr),nullptr);
    return window;
}

void require(bool condition,const char* message){if(!condition)throw std::runtime_error(message);}
void restored(){
    require(sample_rate==original_rate,"sample rate not restored");
    require(strings["RENDER_FILE"]=="original","directory not restored");
    require(strings["RENDER_PATTERN"]=="original-pattern","pattern not restored");
    require(strings["RENDER_EXTRAFILEDIR"]=="original-extra","extra directory not restored");
}
int main(){
    using namespace rmcp;
    base=std::filesystem::temp_directory_path()/("rmcp-render-test-"+std::to_string(GetCurrentProcessId()));
    std::filesystem::create_directories(base);
    EnumProjects=[](int i,char* out,int size)->ReaProject*{
        auto path=(base/"test.rpp").u8string();
        if(out && size>static_cast<int>(path.size()))std::strcpy(out,path.c_str());
        if(i==0x40000000 && !host_rendering)return nullptr;
        return i==0||i==-1||i==0x40000000?reinterpret_cast<ReaProject*>(1):nullptr;};
    GetSetProjectInfo=[](ReaProject*,const char* key,double value,bool set){
        if(std::string(key)=="RENDER_CHANNELS")return 2.0;
        if(std::string(key)=="RENDER_ENDPOS")return 1.0;
        if(std::string(key)!="RENDER_SRATE")return 0.0;
        if(set)sample_rate=value;return sample_rate;};
    GetSetProjectInfo_String=[](ReaProject*,const char* key,char* value,bool set){
        if(set){
            if(fail_set==key){fail_set.clear();return false;}
            strings[key]=value;
        }else if(std::string(key)=="RENDER_TARGETS"){
            if(target_mode=="read-failure")return false;
            auto root=std::filesystem::u8path(strings["RENDER_FILE"]);
            auto path=(root/"render.wav").u8string();
            std::string result=path;
            if(target_mode=="terminated")result+=";"; // Observed in REAPER 7.84.
            if(target_mode=="empty")result="";
            if(target_mode=="delimiter-only")result=";";
            if(target_mode=="leading")result=";"+path;
            if(target_mode=="extra-empty")result=path+";;";
            if(target_mode=="multiple")result=path+";"+(root/"second.wav").u8string();
            if(target_mode=="multiple-terminated")result=path+";"+path+";";
            if(target_mode=="outside")result=(base/"outside.wav").u8string()+";";
            if(target_mode=="traversal")result=(root/".."/"outside.wav").u8string()+";";
            if(target_mode=="existing")std::ofstream(root/"render.wav")<<"do not overwrite";
            std::strcpy(value,result.c_str());
        }else std::strcpy(value,strings[key].c_str());return true;};
    kbd_getTextFromCmd=[](int,KbdSectionInfo*)->const char*{return "File: Render project, using the most recent render settings";};
    Main_OnCommandEx=[](int command,int,ReaProject*){
        require(command==41824,"wrong action");++render_calls;
        sample_rate=44100; // Real host resolves the automatic sample rate.
        if(during_action){during_action();return;}
        if(fail_action)throw std::runtime_error("simulated action failure");
        if(create_output)std::ofstream(std::filesystem::u8path(strings["RENDER_FILE"])/"render.wav")<<"fake test output";};
    strings["RENDER_FILE"]="original";strings["RENDER_PATTERN"]="original-pattern";strings["RENDER_EXTRAFILEDIR"]="original-extra";
    refresh_projects();add_render_operations();
    try{
        auto run=[&](const std::string& mode,const std::string& expected,bool invokes){
            target_mode=mode;
            json args={{"project_id",project_ids.begin()->second},{"confirm",true},
                {"output_directory",(base/std::to_string(++sequence)).u8string()}};
            const int before=render_calls;
            auto job=dispatch("render.start",args,"confirm-destructive");
            require(job.at("state")=="queued" && render_calls==before,"render not deferred");
            run_pending_render();restored();
            require(render_calls==before+(invokes?1:0),"unexpected render action");
            if(expected.empty())require(render_job.at("state")=="output-produced","valid target rejected");
            else require(render_job.at("state")=="failed" && render_job.at("error").at("code")==expected,"wrong failure");
            if(mode=="existing"){
                std::ifstream file(std::filesystem::u8path(render_job.at("output_directory").get<std::string>())/"render.wav");
                std::string content;std::getline(file,content);require(content=="do not overwrite","existing file overwritten");
            }
        };
        run("plain","",true);
        run("terminated","",true);
        for(const auto* mode:{"empty","delimiter-only","leading","extra-empty","multiple","multiple-terminated","outside","traversal","existing"})
            run(mode,"UNSAFE_RENDER_TARGET",false);
        run("read-failure","READ_FAILED",false);
        for(const auto* key:{"RENDER_FILE","RENDER_PATTERN","RENDER_EXTRAFILEDIR"}){
            fail_set=key;run("terminated","EDIT_FAILED",false);
        }
        original_rate=sample_rate=48000;run("terminated","",true);
        create_output=false;run("terminated","RENDER_FAILED",true);
        create_output=true;fail_action=true;run("terminated","RENDER_FAILED",true);
        fail_action=false;
        // Progress and cancellation while the action blocks and pumps messages.
        require(wav_bits("ZXZhdxgAAQ==")==24 && wav_bits("ZXZhdxAAAQ==")==16 && wav_bits("bDNwbUABAAA=")==0 &&
            wav_bits("ZXZhdw==")==0 && wav_bits("")==0,"WAV format decoding failed");
        strings["RENDER_FORMAT"]="ZXZhdxAAAQ=="; // 48000 Hz * 2 channels * 16 bits * 1 s = 192000 bytes.
        const auto id=project_ids.begin()->second;
        auto code=[&](const std::string& method,const json& params){
            try{dispatch(method,params,"confirm-destructive");return std::string("accepted");}
            catch(const Error& e){return e.code;}};
        std::vector<json> seen;std::string failure;int services=0;bool click=false;HWND target_window=nullptr;
        std::function<void()> service;
        render_service=[&]{++services;try{service();}catch(const std::exception& e){failure=e.what();}};
        auto pump=[&](bool wait_cancel){
            const auto limit=GetTickCount64()+5000;MSG message{};
            while(GetTickCount64()<limit){
                while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE)){
                    if(message.hwnd==target_window && message.message==WM_COMMAND && LOWORD(message.wParam)==IDCANCEL)click=true;
                    DispatchMessageW(&message);
                }
                if(!failure.empty() || click || (!wait_cancel && services>=2))return;
                Sleep(5);
            }
            throw std::runtime_error("render service was not reached");};
        auto monitored=[&](std::function<void()> body,std::function<void()> action){
            services=0;click=false;failure.clear();service=std::move(body);during_action=std::move(action);
            target_mode="terminated";original_rate=sample_rate=48000;
            dispatch("render.start",json{{"project_id",id},{"confirm",true},
                {"output_directory",(base/std::to_string(++sequence)).u8string()}},"confirm-destructive");
            run_pending_render();restored();require(failure.empty(),failure.c_str());
            require(!render_active,"render flag leaked");};
        auto cancel_args=[&]{return json{{"project_id",id},{"job_id",render_job.at("job_id")}};};
        auto write=[&](size_t bytes){std::ofstream(std::filesystem::u8path(strings["RENDER_FILE"])/"render.wav",std::ios::binary)<<std::string(bytes,'x');};
        HWND unrelated=dialog(true);require(unrelated!=nullptr,"cannot create test window");
        monitored([&]{
            auto status=dispatch("render.status",json{{"project_id",id}},"read-only");
            require(status.at("state")=="running" && status.at("bytes_written")==96000 &&
                status.at("estimated_percent")==50.0 && status.at("cancel_requested")==false,"wrong progress");
            require(code("project.get",json::object())=="METHOD_NOT_FOUND","unexpected operation");
            operations["probe"]={"read",false,[](const json&){return json(true);}};
            require(code("probe",json::object())=="RENDER_ACTIVE","edit reached a rendering host");
            require(code("render.start",json{{"project_id",id},{"confirm",true}})=="RENDER_ACTIVE","nested render accepted");
            // A dialog that was already open is never clicked.
            require(code("render.cancel",cancel_args())=="CANCEL_UNAVAILABLE","unrelated dialog accepted");
        },[&]{write(96000);pump(false);});
        require(render_job.at("state")=="output-produced","refused cancel changed the result");
        require(dispatch("probe",json::object(),"read-only")==true,"bridge stayed restricted");
        monitored([&]{
            if(render_progress.cancel_requested)return;
            require(code("render.cancel",json{{"project_id",id},{"job_id","other"}})=="JOB_NOT_FOUND","wrong job cancelled");
            host_rendering=false;
            require(code("render.cancel",cancel_args())=="CANCEL_UNAVAILABLE","cancelled outside a render");
            host_rendering=true;
            try{dispatch("render.cancel",cancel_args(),"read-only");throw std::runtime_error("policy bypass");}
            catch(const Error& e){require(e.code=="PERMISSION_DENIED","wrong policy error");}
            require(dispatch("render.cancel",cancel_args(),"confirm-destructive").at("cancel_requested")==true,"cancel not recorded");
            require(dispatch("render.cancel",cancel_args(),"confirm-destructive").at("cancel_requested")==true,"repeat cancel failed");
        },[&]{target_window=dialog(true);write(1000);pump(true);DestroyWindow(target_window);});
        require(click && render_job.at("state")=="cancelled" && render_job.at("bytes")==1000,"cancel result wrong");
        // REAPER then asks whether to save the incomplete file. Only that new question is
        // answered, with Yes, and only after a cancel requested through the bridge.
        for(bool cancelled:{true,false}) {
            HWND earlier=question(),asked=nullptr;std::map<HWND,std::vector<int>> pressed;
            monitored([&]{
                if(cancelled && !render_progress.cancel_requested)dispatch("render.cancel",cancel_args(),"confirm-destructive");
            },[&]{
                target_window=dialog(true);write(1000);pump(cancelled);DestroyWindow(target_window);target_window=nullptr;
                asked=question();HWND other=question(true);
                const auto limit=GetTickCount64()+450;MSG message{};
                while(GetTickCount64()<limit){
                    while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE)){
                        if(message.message==WM_COMMAND)pressed[message.hwnd].push_back(LOWORD(message.wParam));
                        DispatchMessageW(&message);
                    }
                    Sleep(5);
                }
                DestroyWindow(asked);DestroyWindow(other);
            });
            DestroyWindow(earlier);
            if(cancelled)require(pressed.size()==1 && pressed[asked]==std::vector<int>{IDYES},"wrong answer to the save question");
            else require(pressed.empty(),"answered a question without a cancel request");
        }
        monitored([&]{
            require(code("render.cancel",cancel_args())=="CANCEL_UNAVAILABLE","ambiguous dialog accepted");
        },[&]{auto* a=dialog(true);auto* b=dialog(true);write(10);pump(false);DestroyWindow(a);DestroyWindow(b);});
        require(code("render.cancel",cancel_args())=="RENDER_NOT_ACTIVE","finished job cancelled");
        during_action=nullptr;DestroyWindow(unrelated);
        dispatch("render.start",json{{"project_id",id},{"confirm",true},{"output_directory",(base/"queued").u8string()}},"confirm-destructive");
        const int before=render_calls;
        require(dispatch("render.cancel",cancel_args(),"confirm-destructive").at("state")=="cancelled","queued job not cancelled");
        run_pending_render();require(render_calls==before && std::filesystem::is_empty(base/"queued"),"cancelled job ran");
        std::ofstream(base/"voice.RfxChain")<<"test fixture";
        auto presets=resource_files(base,".rfxchain");
        require(presets.at("files").size()==1 && presets.at("read_error")==false,"preset discovery failed");
        std::filesystem::remove_all(base);std::cout<<"Render isolation checks passed ("<<sequence<<" cases)\n";return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';std::filesystem::remove_all(base);return 1;}
}
