#pragma once
#include "bridge.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
namespace rmcp {
// Sequential reader for uncompressed RIFF/RF64 WAV. It never uses the REAPER API.
class WavReader {
    std::ifstream file;
    std::vector<char> buffer;
    template<class T> T value(const char* p) const { T out;std::memcpy(&out,p,sizeof(T));return out; }
    void read(char* out,size_t size) {
        if(!file.read(out,static_cast<std::streamsize>(size)))throw Error("INVALID_AUDIO","The WAV file is incomplete");
    }
public:
    int channels=0,rate=0,bits=0;
    bool floating=false;
    unsigned long long frames=0,position=0;
    explicit WavReader(const std::filesystem::path& path):file(path,std::ios::binary) {
        if(!file)throw Error("READ_FAILED","Cannot open the audio file");
        const auto size=std::filesystem::file_size(path);
        char head[12];read(head,12);
        const bool rf64=!std::memcmp(head,"RF64",4);
        if((!rf64 && std::memcmp(head,"RIFF",4)) || std::memcmp(head+8,"WAVE",4))
            throw Error("UNSUPPORTED_AUDIO","Only uncompressed WAV files are supported");
        unsigned long long at=12,wide=0;
        // Chunk count is bounded so a malformed file cannot stall the host.
        for(int i=0;i<10000 && at+8<=size;++i) {
            char chunk[8];file.seekg(static_cast<std::streamoff>(at));read(chunk,8);
            unsigned long long length=value<uint32_t>(chunk+4);
            if(!std::memcmp(chunk,"ds64",4)) {
                char data[16];if(length<16)throw Error("INVALID_AUDIO","Invalid RF64 header");
                read(data,16);wide=value<uint64_t>(data+8);
            } else if(!std::memcmp(chunk,"fmt ",4)) {
                char f[40]{};if(length<16)throw Error("INVALID_AUDIO","Invalid WAV format header");
                read(f,static_cast<size_t>(std::min(length,40ull)));
                unsigned tag=value<uint16_t>(f);
                if(tag==0xFFFE && length>=40)tag=value<uint16_t>(f+24);
                channels=value<uint16_t>(f+2);rate=static_cast<int>(std::min(value<uint32_t>(f+4),1000000u));bits=value<uint16_t>(f+14);
                floating=tag==3;
                if(!(tag==1 && (bits==16||bits==24||bits==32)) && !(floating && (bits==32||bits==64)))
                    throw Error("UNSUPPORTED_AUDIO","Supported WAV samples: PCM 16/24/32 or float 32/64 bits");
                if(channels<1 || channels>2)throw Error("UNSUPPORTED_AUDIO","Only mono and stereo files are supported");
                if(rate<8000 || rate>384000)throw Error("UNSUPPORTED_AUDIO","Unsupported sample rate");
                if(value<uint16_t>(f+12)!=channels*bits/8)throw Error("INVALID_AUDIO","Inconsistent WAV block size");
            } else if(!std::memcmp(chunk,"data",4)) {
                if(!channels)throw Error("INVALID_AUDIO","WAV data precedes its format");
                if(rf64 && length==0xFFFFFFFFull)length=wide;
                if(length>size-at-8)throw Error("INVALID_AUDIO","The WAV file is incomplete");
                frames=length/static_cast<unsigned>(channels*bits/8);
                if(!frames)throw Error("INVALID_AUDIO","The WAV file has no audio");
                file.seekg(static_cast<std::streamoff>(at+8));
                return;
            }
            at+=8+length+(length&1);
        }
        throw Error("INVALID_AUDIO","No audio data was found in the WAV file");
    }
    // Appends up to `count` interleaved frames; returns how many were read.
    size_t next(std::vector<double>& out,size_t count) {
        count=static_cast<size_t>(std::min<unsigned long long>(count,frames-position));
        const size_t width=static_cast<size_t>(bits/8),samples=count*static_cast<size_t>(channels);
        buffer.resize(samples*width);out.resize(samples);
        if(count)read(buffer.data(),buffer.size());
        for(size_t i=0;i<samples;++i) {
            const char* p=buffer.data()+i*width;double v;
            if(floating)v=bits==32?value<float>(p):value<double>(p);
            else if(bits==16)v=value<int16_t>(p)/32768.0;
            else if(bits==32)v=value<int32_t>(p)/2147483648.0;
            else {
                const uint32_t raw=static_cast<uint32_t>(static_cast<unsigned char>(p[0]))<<8|
                    static_cast<uint32_t>(static_cast<unsigned char>(p[1]))<<16|
                    static_cast<uint32_t>(static_cast<unsigned char>(p[2]))<<24;
                v=static_cast<int32_t>(raw)/2147483648.0;
            }
            if(!std::isfinite(v))throw Error("INVALID_AUDIO","The file contains invalid samples (NaN or infinity)");
            out[i]=v;
        }
        position+=count;return count;
    }
};
// ITU-R BS.1770 loudness and true peak, EBU Tech 3341/3342 windows and range.
class LoudnessMeter {
    static constexpr double pi=3.14159265358979323846;
    struct Biquad {
        double b0=1,b1=0,b2=0,a1=0,a2=0;
        struct State { double z1=0,z2=0; };
        double run(double x,State& s) const {
            const double y=b0*x+s.z1;s.z1=b1*x-a1*y+s.z2;s.z2=b2*x-a2*y;return y;
        }
    };
    int channels,factor;
    size_t hop,filled=0;
    Biquad shelf,highpass;
    std::vector<Biquad::State> first,second;
    double sum=0;
    std::vector<double> steps; // K-weighted mean square of each 100 ms step.
    static constexpr int half=24;
    std::vector<std::vector<double>> phases;
    std::vector<std::vector<double>> history;
    size_t cursor=0;
    double sample_peak=0,true_peak=0;
    static double lufs(double energy) { return -0.691+10*std::log10(energy); }
    static json level(double energy) { return energy>0?json(lufs(energy)):json(nullptr); }
    static json decibels(double amplitude) { return amplitude>0?json(20*std::log10(amplitude)):json(nullptr); }
    std::vector<double> windows(size_t length) const {
        std::vector<double> out;
        for(size_t end=length;end<=steps.size();++end) {
            double total=0;for(size_t i=end-length;i<end;++i)total+=steps[i];
            out.push_back(total/static_cast<double>(length));
        }
        return out;
    }
    static double mean_above(const std::vector<double>& values,double gate,bool& any) {
        double total=0;size_t count=0;
        for(double v:values)if(v>0 && lufs(v)>gate){total+=v;++count;}
        any=count>0;return any?total/static_cast<double>(count):0;
    }
public:
    LoudnessMeter(int channel_count,int rate):channels(channel_count),
        factor(rate<96000?4:rate<192000?2:1),hop(static_cast<size_t>((rate+5)/10)),
        first(static_cast<size_t>(channel_count)),second(static_cast<size_t>(channel_count)) {
        // Analog prototypes of the BS.1770 filters, valid at any sample rate.
        double k=std::tan(pi*1681.974450955533/rate),q=0.7071752369554196;
        const double vh=std::pow(10.0,3.999843853973347/20),vb=std::pow(vh,0.4996667741545416);
        double a0=1+k/q+k*k;
        shelf={(vh+vb*k/q+k*k)/a0,2*(k*k-vh)/a0,(vh-vb*k/q+k*k)/a0,2*(k*k-1)/a0,(1-k/q+k*k)/a0};
        k=std::tan(pi*38.13547087602444/rate);q=0.5003270373238773;a0=1+k/q+k*k;
        highpass={1,-2,1,2*(k*k-1)/a0,(1-k/q+k*k)/a0};
        // Windowed-sinc interpolator, split into one short filter per output phase.
        phases.resize(static_cast<size_t>(factor));
        for(int i=0;factor>1 && i<=2*half;++i) {
            const double t=static_cast<double>(i-half)/factor*pi;
            const double sinc=i==half?1:std::sin(t)/t;
            phases[static_cast<size_t>(i%factor)].push_back(sinc*0.5*(1-std::cos(pi*i/half)));
        }
        history.assign(static_cast<size_t>(channels),std::vector<double>(32,0.0));
    }
    void add(const double* samples,size_t frames) {
        for(size_t f=0;f<frames;++f) {
            for(size_t c=0;c<static_cast<size_t>(channels);++c) {
                const double x=samples[f*static_cast<size_t>(channels)+c];
                const double y=highpass.run(shelf.run(x,first[c]),second[c]);sum+=y*y;
                sample_peak=std::max(sample_peak,std::abs(x));
                if(factor>1)interpolate(c,x);
            }
            cursor=(cursor+1)&31;
            if(++filled==hop){steps.push_back(sum/static_cast<double>(hop));sum=0;filled=0;}
        }
    }
    void interpolate(size_t c,double x) {
        auto& h=history[c];h[cursor]=x;
        for(auto& phase:phases) {
            double y=0;
            for(size_t i=0;i<phase.size();++i)y+=phase[i]*h[(cursor-i)&31];
            true_peak=std::max(true_peak,std::abs(y));
        }
    }
    json result() {
        // Flush the interpolator so a peak in the last samples is not missed.
        if(factor>1)for(int i=0;i<2*half/factor+1;++i) {
            for(size_t c=0;c<static_cast<size_t>(channels);++c)interpolate(c,0);
            cursor=(cursor+1)&31;
        }
        const auto momentary=windows(4),short_term=windows(30);
        bool any=false;json integrated=nullptr,range=nullptr;
        double mean=mean_above(momentary,-70,any);
        if(any){mean=mean_above(momentary,std::max(-70.0,lufs(mean)-10),any);if(any)integrated=lufs(mean);}
        mean=mean_above(short_term,-70,any);
        if(any) {
            const double gate=std::max(-70.0,lufs(mean)-20);std::vector<double> kept;
            for(double v:short_term)if(v>0 && lufs(v)>gate)kept.push_back(lufs(v));
            std::sort(kept.begin(),kept.end());
            if(!kept.empty()) {
                const double last=static_cast<double>(kept.size()-1);
                range=kept[static_cast<size_t>(last*0.95+0.5)]-kept[static_cast<size_t>(last*0.10+0.5)];
            }
        }
        const double m=momentary.empty()?0:*std::max_element(momentary.begin(),momentary.end());
        const double s=short_term.empty()?0:*std::max_element(short_term.begin(),short_term.end());
        return {{"integrated_lufs",integrated},{"loudness_range_lu",range},
            {"max_momentary_lufs",level(m)},{"max_short_term_lufs",level(s)},
            {"sample_peak_dbfs",decibels(sample_peak)},
            {"true_peak_dbtp",decibels(std::max(sample_peak,true_peak))},{"oversampling",factor}};
    }
};
}
