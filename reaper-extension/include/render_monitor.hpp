#pragma once
#include "adapter.hpp"
#include <optional>
namespace rmcp {
// The render action blocks REAPER's main thread but pumps window messages for its
// own progress window. A thread timer is dispatched by that pump, which lets the
// bridge answer the read/cancel subset without any worker thread.
inline std::function<void()> render_service;
// Runs on every tick of an active render, with or without a client request.
inline std::function<void()> render_attention;
class RenderPump {
    UINT_PTR timer;
    static void CALLBACK fire(HWND,UINT,UINT_PTR,DWORD) noexcept {
        static bool nested=false;
        if(nested || !render_active || !render_service)return;
        nested=true;
        try{render_service();}catch(...){}
        try{if(render_attention)render_attention();}catch(...){}
        nested=false;
    }
public:
    RenderPump():timer(SetTimer(nullptr,0,100,fire)){render_active=true;}
    ~RenderPump(){render_active=false;if(timer)KillTimer(nullptr,timer);}
    RenderPump(const RenderPump&)=delete;
    RenderPump& operator=(const RenderPump&)=delete;
};
// Visible dialogs of this thread that offer an enabled Cancel button.
inline std::set<HWND> cancellable_dialogs() {
    std::set<HWND> found;
    EnumThreadWindows(GetCurrentThreadId(),[](HWND window,LPARAM data)->BOOL{
        wchar_t name[16]{};GetClassNameW(window,name,16);
        auto* button=GetDlgItem(window,IDCANCEL);
        if(std::wstring(name)==L"#32770" && IsWindowVisible(window) && button && IsWindowEnabled(button))
            reinterpret_cast<std::set<HWND>*>(data)->insert(window);
        return TRUE;
    },reinterpret_cast<LPARAM>(&found));
    return found;
}
// After a cancel, REAPER 7.84 asks whether to save the incomplete files: a dialog with
// exactly Yes and No among its standard buttons.
inline std::set<HWND> yes_no_dialogs() {
    std::set<HWND> found;
    EnumThreadWindows(GetCurrentThreadId(),[](HWND window,LPARAM data)->BOOL{
        wchar_t name[16]{};GetClassNameW(window,name,16);
        if(std::wstring(name)==L"#32770" && IsWindowVisible(window) && GetDlgItem(window,IDYES) &&
            GetDlgItem(window,IDNO) && !GetDlgItem(window,IDOK) && !GetDlgItem(window,IDCANCEL))
            reinterpret_cast<std::set<HWND>*>(data)->insert(window);
        return TRUE;
    },reinterpret_cast<LPARAM>(&found));
    return found;
}
// Reads the size through a handle: directory metadata lags while a file is open.
inline std::optional<unsigned long long> live_file_size(const std::filesystem::path& path) {
    HANDLE file=CreateFileW(path.c_str(),FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file==INVALID_HANDLE_VALUE)return std::nullopt;
    LARGE_INTEGER size{};const bool ok=GetFileSizeEx(file,&size)!=0;CloseHandle(file);
    if(!ok)return std::nullopt;
    return static_cast<unsigned long long>(size.QuadPart);
}
// WAV sink configuration is base64("evaw" + bit depth + ...). Anything else is unknown.
inline int wav_bits(const std::string& format) {
    if(format.rfind("ZXZhd",0)!=0 || format.size()<8)return 0;
    static const std::string alphabet="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    unsigned bits=0;
    for(size_t i=4;i<8;++i){auto at=alphabet.find(format[i]);if(at==std::string::npos)return 0;bits=bits<<6|static_cast<unsigned>(at);}
    const int depth=static_cast<int>(bits>>8&255);
    if((bits>>16&255)!='w')return 0;
    return depth==16 || depth==24 || depth==32 || depth==64 ? depth : 0;
}
}
