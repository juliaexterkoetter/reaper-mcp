#pragma once
#include "bridge.hpp"
#include <algorithm>
#include <cctype>
namespace rmcp {
// Lexical and volume checks shared by every operation that accepts a path.
inline void require_local(const std::filesystem::path& path,const char* message) {
    auto native=path;native.make_preferred();
    if(!native.is_absolute() || native.u8string().rfind("\\\\",0)==0 ||
        GetDriveTypeW(native.root_path().c_str())==DRIVE_REMOTE)
        throw Error("INVALID_PATH",message);
}
inline bool has_extension(const std::filesystem::path& path,const std::string& expected) {
    auto extension=path.extension().u8string();
    std::transform(extension.begin(),extension.end(),extension.begin(),
        [](unsigned char c){return static_cast<char>(std::tolower(c));});
    return extension==expected;
}
// Rejects names Windows would reinterpret: streams, devices, wildcards, trailing dots.
inline void require_plain_filename(const std::filesystem::path& path) {
    auto name=path.filename().u8string();
    bool control=std::any_of(name.begin(),name.end(),[](unsigned char c){return c<32;});
    if(name.empty() || path.filename().native().size()>255 || control ||
        name.find_first_of("<>:\"/\\|?*")!=std::string::npos || name.back()=='.' || name.back()==' ')
        throw Error("INVALID_PATH","File name contains characters Windows does not allow");
    auto stem=name.substr(0,name.find('.'));
    while(!stem.empty() && stem.back()==' ')stem.pop_back();
    std::transform(stem.begin(),stem.end(),stem.begin(),
        [](unsigned char c){return static_cast<char>(std::toupper(c));});
    bool numbered=stem.size()==4 && (stem.rfind("COM",0)==0 || stem.rfind("LPT",0)==0) &&
        std::isdigit(static_cast<unsigned char>(stem[3]));
    if(stem=="CON" || stem=="PRN" || stem=="AUX" || stem=="NUL" || numbered)
        throw Error("INVALID_PATH","File name is reserved by Windows");
}
inline bool same_file(const std::filesystem::path& a,const std::filesystem::path& b) {
    std::error_code ec;
    if(std::filesystem::equivalent(a,b,ec) && !ec)return true;
    return CompareStringOrdinal(a.c_str(),-1,b.c_str(),-1,TRUE)==CSTR_EQUAL;
}
}
