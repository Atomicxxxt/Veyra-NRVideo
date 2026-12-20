#include "veyra/ngx/Sm86Mod.h"

#include <windows.h>

#include <cstdlib>
#include <format>
#include <mutex>
#include <system_error>

#include "veyra/Log.h"
#include "veyra/RuntimePaths.h"

namespace veyra::ngx::sm86 {

namespace {

struct State {
    std::mutex mutex;
    bool loaded = false;
    Profile profile;
    bool ngxInitialized = false;
};

State& state()
{
    static State instance;
    return instance;
}

bool isFile(const std::filesystem::path& path)
{
    std::error_code ec;
    return std::filesystem::is_regular_file(path, ec);
}

} // namespace

std::filesystem::path modDirectory()
{
    wchar_t text[32768]{};
    if (GetEnvironmentVariableW(L"VEYRA_TEST_DLSSG_SM86_DIR", text, 32768) > 0 && text[0] != L'\0')
        return std::filesystem::path(text);
    return runtime::applicationRoot() / L"dlssg-sm86";
}

bool payloadPresent(const std::filesystem::path& directory)
{
    return payloadPresent(directory, Profile{true, SrMode::MInt8});
}

bool payloadPresent(const std::filesystem::path& directory, const Profile& profile)
{
    if (!isFile(directory / L"version.dll") ||
        !isFile(directory / L"dlssg_sm86" / L"backend" / L"sm86_backend.dll"))
        return false;
    if (profile.fg &&
        (!isFile(directory / L"dlssg_sm86" / L"kernels" / L"fg_kernels.dll") ||
         !isFile(directory / L"dlssg_sm86" / L"runtime" / L"nvngx_dlssg.dll")))
        return false;
    if (profile.sr != SrMode::Off &&
        (!isFile(directory / L"dlssg_sm86" / L"sr" / L"nvngx_dlss.dll") ||
         !isFile(directory / L"dlssg_sm86" / L"sr" / L"sr_kernels.dll")))
        return false;
    return true;
}

void noteNgxCoreInitialized()
{
    auto& s = state();
    std::lock_guard lock(s.mutex);
    s.ngxInitialized = true;
}

bool ngxCoreInitialized()
{
    auto& s = state();
    std::lock_guard lock(s.mutex);
    return s.ngxInitialized;
}

bool loaded()
{
    auto& s = state();
    std::lock_guard lock(s.mutex);
    return s.loaded;
}

Profile loadedProfile()
{
    auto& s = state();
    std::lock_guard lock(s.mutex);
    return s.profile;
}

bool restartRequiredFor(bool loaded, const Profile& loadedProfile, bool ngxInitialized,
                        const Profile& want, bool stockDlssFg, bool stockDlssSr)
{
    if (!loaded)
        return !want.empty() && ngxInitialized;
    if (want.fg && !loadedProfile.fg) return true;
    if (want.sr != SrMode::Off && loadedProfile.sr != want.sr) return true;
    if (stockDlssFg && loadedProfile.fg) return true;
    if (stockDlssSr && loadedProfile.sr != SrMode::Off) return true;
    return false;
}

bool restartRequired(const Profile& want, bool stockDlssFg, bool stockDlssSr)
{
    auto& s = state();
    std::lock_guard lock(s.mutex);
    return restartRequiredFor(s.loaded, s.profile, s.ngxInitialized, want, stockDlssFg, stockDlssSr);
}

std::string iniText(const Profile& profile)
{
    // Level 2 records configuration, runtime redirects and the FG/SR gates;
    // the override exists for support diagnostics only.
    int level = 2;
    wchar_t levelText[8]{};
    if (GetEnvironmentVariableW(L"VEYRA_DLSSG_SM86_LOG_LEVEL", levelText, 8) > 0) {
        wchar_t* end = nullptr;
        const long value = std::wcstol(levelText, &end, 10);
        if (end && end != levelText && *end == L'\0' && value >= 0 && value <= 3) level = int(value);
    }
    std::string text;
    text += "; Written by Veyra for the dlssg_for_sm86 mount; regenerated on every launch.\r\n";
    text += "[General]\r\n";
    text += profile.fg ? "Enabled=1\r\n" : "Enabled=0\r\n";
    // Explicit values: a missing Optimized key means tier 0 and MaxGeneratedFrames
    // answers DLSSG.MultiFrameCountMax (5 = 2X..6X).
    text += "[FrameGeneration]\r\nEngine=DLSS\r\nMaxGeneratedFrames=5\r\n";
    text += "[DLSSG]\r\nOptimized=1\r\nMode=Performance\r\nPreset=A\r\n";
    text += "[SuperResolution]\r\nMode=";
    switch (profile.sr) {
    case SrMode::MInt8: text += "M-INT8"; break;
    case SrMode::MPerf: text += "M-PERF"; break;
    case SrMode::LInt8: text += "L-INT8"; break;
    case SrMode::LPerf: text += "L-PERF"; break;
    case SrMode::Off: text += "Off"; break;
    }
    text += "\r\n[RayReconstruction]\r\nMode=Off\r\n";
    text += "[Runtime]\r\nMode=Bundled\r\n";
    // Veyra owns its own NVAPI spoofing; the mod's game-architecture redirect
    // would fight the stock paths.
    text += "[Compatibility]\r\nSpoofArchToGame=0\r\n";
    text += "[Logging]\r\nLevel=" + std::to_string(level) + "\r\nDirectory=dlssg_sm86\\logs\r\n";
    return text;
}

bool writeIniAtomic(const std::filesystem::path& path, const std::string& text, std::string& error)
{
    std::error_code ec;
    if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path(), ec);
    if (ec) {
        error = std::format("cannot create directory {}: {}", runtime::pathUtf8(path.parent_path()), ec.message());
        return false;
    }
    const auto temporary = path.parent_path() / (path.filename().wstring() + L".tmp");
    HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        error = std::format("cannot create {} (win32 {})", runtime::pathUtf8(temporary), GetLastError());
        return false;
    }
    DWORD written = 0;
    const bool writeOk = WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &written, nullptr) != 0 &&
                         written == text.size();
    const DWORD writeError = writeOk ? 0 : GetLastError();
    (void)FlushFileBuffers(file);
    CloseHandle(file);
    if (!writeOk) {
        DeleteFileW(temporary.c_str());
        error = std::format("cannot write {} (win32 {})", runtime::pathUtf8(temporary), writeError);
        return false;
    }
    if (!MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        const DWORD moveError = GetLastError();
        DeleteFileW(temporary.c_str());
        error = std::format("cannot replace {} (win32 {})", runtime::pathUtf8(path), moveError);
        return false;
    }
    return true;
}

bool prepareGraph(const Profile& want, bool stockDlssFg, bool stockDlssSr, std::string& error)
{
    auto& s = state();
    std::lock_guard lock(s.mutex);
    if (restartRequiredFor(s.loaded, s.profile, s.ngxInitialized, want, stockDlssFg, stockDlssSr)) {
        if (!s.loaded && !want.empty()) {
            error = "dlssg_for_sm86 只能在 NGX 核心首次初始化之前挂载，需要重启 Veyra";
        } else if (s.loaded && want.sr != SrMode::Off && s.profile.sr != SrMode::Off && s.profile.sr != want.sr) {
            error = "dlssg_for_sm86 已按另一档超分档位（M/L · 精准/性能）加载，需要重启 Veyra";
        } else {
            error = "dlssg_for_sm86 已挂载，与当前 DLSS 选择冲突，需要重启 Veyra";
        }
        return false;
    }
    if (s.loaded || want.empty()) return true;

    const auto directory = modDirectory();
    if (!payloadPresent(directory, want)) {
        error = "缺少 dlssg_for_sm86 组件：" + runtime::pathUtf8(directory);
        return false;
    }
    std::string writeError;
    if (!writeIniAtomic(directory / L"dlssg_sm86.ini", iniText(want), writeError)) {
        error = "写入 dlssg_sm86.ini 失败：" + writeError;
        return false;
    }
    const auto proxy = directory / L"version.dll";
    HMODULE module = LoadLibraryExW(proxy.c_str(), nullptr,
                                    LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!module) {
        error = std::format("加载 dlssg_for_sm86 代理失败（Win32 {}）：{}", GetLastError(), runtime::pathUtf8(proxy));
        return false;
    }
    HMODULE pinned = nullptr;
    (void)GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                             reinterpret_cast<LPCWSTR>(module), &pinned);
    s.loaded = true;
    s.profile = want;
    return true;
}

void setStateForTest(const TestState& test)
{
    auto& s = state();
    std::lock_guard lock(s.mutex);
    s.loaded = test.loaded;
    s.profile = test.profile;
    s.ngxInitialized = test.ngxInitialized;
}

} // namespace veyra::ngx::sm86
