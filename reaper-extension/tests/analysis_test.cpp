#include "bridge.hpp"
#define REAPERAPI_IMPLEMENT
#include "analysis.hpp"
#include <cstring>
#include <iostream>

using namespace rmcp;
std::filesystem::path base;
void require(bool condition,const std::string& message){if(!condition)throw std::runtime_error(message);}
template<class T> void put(std::string& out,T value){out.append(reinterpret_cast<const char*>(&value),sizeof(value));}
struct Format{int rate=48000,channels=2,bits=16;bool floating=false,rf64=false,extensible=false;};
std::filesystem::path wav(const std::string& name,const Format& f,double seconds,const std::function<double(double,long long)>& signal){
    std::string data;const long long frames=std::llround(seconds*f.rate);
    for(long long i=0;i<frames;++i)for(int c=0;c<f.channels;++c){
        const double v=signal(static_cast<double>(i)/f.rate,i);
        if(f.floating && f.bits==32)put(data,static_cast<float>(v));
        else if(f.floating)put(data,v);
        else if(f.bits==16)put(data,static_cast<int16_t>(std::lround(v*32767)));
        else if(f.bits==32)put(data,static_cast<int32_t>(std::llround(v*2147483647.0)));
        else{const auto s=static_cast<int32_t>(std::lround(v*8388607));data.append(reinterpret_cast<const char*>(&s),3);}
    }
    std::string body="WAVE";
    if(f.rf64){body+="ds64";put(body,uint32_t(28));put(body,uint64_t(0));put(body,uint64_t(data.size()));put(body,uint64_t(frames));put(body,uint32_t(0));}
    body+="JUNK";put(body,uint32_t(3));body+=std::string(4,'\0'); // Odd chunk plus padding.
    const int block=f.channels*f.bits/8;const uint16_t tag=f.floating?3:1;
    body+="fmt ";put(body,uint32_t(f.extensible?40:16));put(body,uint16_t(f.extensible?0xFFFE:tag));put(body,uint16_t(f.channels));
    put(body,uint32_t(f.rate));put(body,uint32_t(f.rate*block));put(body,uint16_t(block));put(body,uint16_t(f.bits));
    if(f.extensible){put(body,uint16_t(22));put(body,uint16_t(f.bits));put(body,uint32_t(3));put(body,tag);body+=std::string(14,'\0');}
    body+="data";put(body,uint32_t(f.rf64?0xFFFFFFFFu:static_cast<uint32_t>(data.size())));body+=data;
    std::string out=f.rf64?"RF64":"RIFF";put(out,uint32_t(f.rf64?0xFFFFFFFFu:static_cast<uint32_t>(body.size())));
    const auto path=base/name;std::ofstream(path,std::ios::binary)<<out<<body;return path;
}
double tone(double t,double db,double hz=1000){return std::pow(10.0,db/20)*std::sin(2*3.14159265358979323846*hz*t);}
int main(){
    base=std::filesystem::temp_directory_path()/("rmcp-analysis-test-"+std::to_string(GetCurrentProcessId()));
    std::filesystem::create_directories(base);
    EnumProjects=[](int i,char*,int)->ReaProject*{return i==0||i==-1?reinterpret_cast<ReaProject*>(1):nullptr;};
    refresh_projects();add_analysis_operations();
    const auto id=project_ids.begin()->second;
    try{
        auto start=[&](const json& path){return dispatch("analysis.start",json{{"project_id",id},{"path",path}},"read-only");};
        auto finish=[&]{
            for(int i=0;i<100000 && pending_analysis;++i)step_analysis();
            return dispatch("analysis.status",json{{"project_id",id}},"read-only");};
        auto measure=[&](const std::filesystem::path& path){
            start(path.u8string());auto status=finish();
            require(status.at("state")=="completed",path.filename().string()+": "+status.dump());return status.at("measurements");};
        auto about=[&](const json& m,const char* key,double expected,double low,double high,const std::string& name){
            require(!m.at(key).is_null(),name+": "+key+" is null");const double v=m.at(key).get<double>();
            require(v>=expected-low && v<=expected+high,name+": "+key+"="+std::to_string(v)+", expected "+std::to_string(expected));};
        auto code=[&](const json& path){try{start(path);return std::string("accepted");}catch(const Error& e){return e.code;}};

        // EBU Tech 3341 cases 1-3: tones and gating, +-0.1 LU.
        auto m=measure(wav("ebu1.wav",{},20,[](double t,long long){return tone(t,-23);}));
        for(const auto* key:{"integrated_lufs","max_momentary_lufs","max_short_term_lufs"})about(m,key,-23,.1,.1,"ebu1");
        about(m,"sample_peak_dbfs",-23,.05,.05,"ebu1");about(m,"loudness_range_lu",0,.1,.1,"ebu1");
        m=measure(wav("ebu3.wav",{},80,[](double t,long long){return tone(t,t<10||t>=70?-36:-23);}));
        about(m,"integrated_lufs",-23,.1,.1,"ebu3");
        // EBU Tech 3342 case 1: 10 LU range, +-1 LU.
        m=measure(wav("range.wav",{},40,[](double t,long long){return tone(t,t<20?-20:-30);}));
        about(m,"loudness_range_lu",10,1,1,"range");
        // EBU Tech 3341 true peak: fs/4 at 45 degrees hides 3 dB between samples (+0.2/-0.4 dB).
        m=measure(wav("peak.wav",{48000,2,24},2,[](double,long long i){return .5*std::sin(3.14159265358979323846*(i/2.0+.25));}));
        about(m,"sample_peak_dbfs",-9.03,.05,.05,"peak");about(m,"true_peak_dbtp",-6.02,.4,.2,"peak");
        // One channel carries half the energy of two identical channels.
        m=measure(wav("mono.wav",{44100,1,24},5,[](double t,long long){return tone(t,-20);}));
        about(m,"integrated_lufs",-23,.1,.1,"mono");
        for(const auto& f:{Format{44100,2,32},Format{48000,2,32,true},Format{96000,2,64,true},Format{192000,2,24},Format{48000,2,24,false,true},Format{48000,2,24,false,false,true}}){
            const auto name=std::to_string(f.rate)+"-"+std::to_string(f.bits)+(f.rf64?"-rf64":"")+(f.extensible?"-ext":"");
            about(measure(wav(name+".wav",f,3.5,[](double t,long long){return tone(t,-23);})),"integrated_lufs",-23,.1,.1,name);
        }
        m=measure(wav("silence.wav",{},4,[](double,long long){return 0.0;}));
        for(const auto* key:{"integrated_lufs","loudness_range_lu","max_momentary_lufs","sample_peak_dbfs","true_peak_dbtp"})
            require(m.at(key).is_null(),std::string("silence produced ")+key);
        m=measure(wav("short.wav",{},.2,[](double t,long long){return tone(t,-6);}));
        require(m.at("integrated_lufs").is_null() && !m.at("sample_peak_dbfs").is_null(),"short file invented loudness");

        // Work is sliced, observable and exclusive.
        const auto longer=wav("sliced.wav",{},60,[](double t,long long){return tone(t,-23);});
        require(start(longer.u8string()).at("percent")==0.0,"analysis was not deferred");
        step_analysis(std::chrono::milliseconds(0));
        const auto running=analysis_status(json{{"project_id",id}});
        require(running.at("state")=="running" && running.at("percent").get<double>()<1,"slice was unbounded");
        require(code(longer.u8string())=="ANALYSIS_BUSY","concurrent analysis accepted");
        std::ofstream(longer,std::ios::app|std::ios::binary)<<"changed";
        require(finish().at("error").at("code")=="FILE_CHANGED","modified file accepted");

        // Invalid inputs fail before work starts.
        require(code(nullptr)=="NO_RENDER_OUTPUT","missing render accepted");
        render_job={{"state","output-produced"},{"project_id","another"},{"target",longer.u8string()}};
        require(code(nullptr)=="NO_RENDER_OUTPUT","another project's render analyzed");
        render_job={{"state","cancelled"},{"project_id",id},{"target",longer.u8string()}};
        require(code(nullptr)=="NO_RENDER_OUTPUT","cancelled render accepted");
        render_job={{"state","output-produced"},{"project_id",id},{"target",(base/"mono.wav").u8string()}};
        require(code(nullptr)=="accepted" && finish().at("channels")==1,"last render not analyzed");
        require(analysis_status(json{{"project_id","another"}})==json{{"state","idle"}},"another project sees this analysis");
        require(code("relative.wav")=="INVALID_PATH" && code("//server/share/a.wav")=="INVALID_PATH","nonlocal path accepted");
        require(code((base/"none.wav").u8string())=="FILE_NOT_FOUND","missing file accepted");
        std::ofstream(base/"song.mp3")<<"x";require(code((base/"song.mp3").u8string())=="UNSUPPORTED_AUDIO","MP3 accepted");
        std::ofstream(base/"fake.wav")<<"this is not a wave file at all";require(code((base/"fake.wav").u8string())=="UNSUPPORTED_AUDIO","fake accepted");
        std::ofstream(base/"tiny.wav")<<"RIFF";require(code((base/"tiny.wav").u8string())=="INVALID_AUDIO","tiny accepted");
        const auto cut=wav("cut.wav",{},1,[](double t,long long){return tone(t,-23);});
        std::filesystem::resize_file(cut,1000);require(code(cut.u8string())=="INVALID_AUDIO","truncated accepted");
        const Format surround{48000,6,16};
        require(code(wav("surround.wav",surround,.1,[](double,long long){return 0.0;}).u8string())=="UNSUPPORTED_AUDIO","surround accepted");
        start(wav("nan.wav",{48000,2,32,true},1,[](double,long long i){return i==9?std::nan(""):0.0;}).u8string());
        require(finish().at("error").at("code")=="INVALID_AUDIO","NaN accepted");
        std::filesystem::remove_all(base);std::cout<<"Loudness and WAV checks passed\n";return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';pending_analysis.reset();std::error_code ec;std::filesystem::remove_all(base,ec);return 1;}
}
