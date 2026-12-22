#pragma once
#include "loudness.hpp"
#include "render.hpp"
#include <memory>
namespace rmcp {
struct Analysis {
    std::filesystem::path path;
    std::filesystem::file_time_type modified;
    unsigned long long size;
    WavReader reader;
    LoudnessMeter meter;
    std::vector<double> samples;
    explicit Analysis(const std::filesystem::path& p):path(p),modified(std::filesystem::last_write_time(p)),
        size(std::filesystem::file_size(p)),reader(p),meter(reader.channels,reader.rate){}
};
inline json analysis_job={{"state","idle"}};
inline std::unique_ptr<Analysis> pending_analysis;
inline unsigned long long next_analysis=0;
constexpr double max_analysis_seconds=6*3600;
inline std::map<std::string,json> ended_analyses;
inline json analysis_status(const json& p) {
    const bool mine=analysis_job.value("project_id","")==p.at("project_id");
    auto ended=ended_analyses.find(p.at("project_id").get<std::string>());
    auto result=mine?analysis_job:ended!=ended_analyses.end()?ended->second:json{{"state","idle"}};
    if(pending_analysis && mine)result["percent"]=std::floor(1000.0*static_cast<double>(pending_analysis->reader.position)/
        static_cast<double>(pending_analysis->reader.frames))/10;
    return result;
}
inline json start_analysis(const json& p) {
    project(p);
    if(pending_analysis)throw Error("ANALYSIS_BUSY","An analysis is already running; read its status");
    std::filesystem::path path;
    if(p.contains("path") && !p.at("path").is_null())path=std::filesystem::u8path(text(p,"path",32700));
    else {
        const auto render=render_job_for(p);
        if(render.value("state","")!="output-produced")
            throw Error("NO_RENDER_OUTPUT","No finished render in this session; pass a WAV path");
        path=std::filesystem::u8path(render.at("target").get<std::string>());
    }
    require_local(path,"Analysis needs an absolute path on a local drive");
    if(!has_extension(path,".wav"))throw Error("UNSUPPORTED_AUDIO","Only .wav files are supported");
    std::error_code ec;path=std::filesystem::canonical(path,ec);
    if(ec || !std::filesystem::is_regular_file(path))throw Error("FILE_NOT_FOUND","Audio file not found");
    require_local(path,"The resolved file must be on a local drive");
    auto job=std::make_unique<Analysis>(path);
    const double seconds=static_cast<double>(job->reader.frames)/job->reader.rate;
    if(seconds>max_analysis_seconds)throw Error("RESULT_LIMIT","Files longer than 6 hours are not analyzed");
    if(analysis_job.contains("project_id"))ended_analyses[analysis_job.at("project_id").get<std::string>()]=analysis_job;
    analysis_job={{"state","running"},{"project_id",p.at("project_id")},{"analysis_id","analysis-"+std::to_string(++next_analysis)},
        {"path",path.u8string()},{"duration_seconds",seconds},{"sample_rate",job->reader.rate},
        {"channels",job->reader.channels}};
    pending_analysis=std::move(job);
    return analysis_status(p);
}
// Spends a small slice of each timer tick, so the REAPER interface stays responsive.
inline void step_analysis(std::chrono::milliseconds budget=std::chrono::milliseconds(10)) {
    if(!pending_analysis)return;
    auto& job=*pending_analysis;
    try {
        const auto end=std::chrono::steady_clock::now()+budget;
        do {
            const auto count=job.reader.next(job.samples,2048);
            if(count){job.meter.add(job.samples.data(),count);continue;}
            if(std::filesystem::last_write_time(job.path)!=job.modified || std::filesystem::file_size(job.path)!=job.size)
                throw Error("FILE_CHANGED","The file changed during analysis; analyze it again");
            analysis_job["measurements"]=job.meter.result();analysis_job["state"]="completed";
            pending_analysis.reset();return;
        } while(std::chrono::steady_clock::now()<end);
    }catch(const Error& e){analysis_job["state"]="failed";analysis_job["error"]={{"code",e.code},{"message",e.what()}};pending_analysis.reset();}
    catch(...){analysis_job["state"]="failed";analysis_job["error"]={{"code","READ_FAILED"},{"message","The audio file could not be read"}};pending_analysis.reset();}
}
inline void add_analysis_operations() {
    operations["analysis.start"]={"read",false,start_analysis};
    operations["analysis.status"]={"read",false,[](const json& p){project(p);return analysis_status(p);}};
}
}
