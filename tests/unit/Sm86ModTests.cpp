#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include "veyra/engine/Sm86Policy.h"
#include "veyra/ngx/Sm86Mod.h"

#include <windows.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace {
int failures = 0;
void check(bool ok, const char* what)
{
    if (!ok) {
        ++failures;
        std::printf("FAIL %s\n", what);
    }
}
bool contains(const std::string& text, const char* needle) { return text.find(needle) != std::string::npos; }
std::string readFile(const std::filesystem::path& path)
{
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}
std::wstring getEnv(const wchar_t* name)
{
    wchar_t buffer[1024]{};
    const DWORD length = GetEnvironmentVariableW(name, buffer, 1024);
    return length > 0 && length < 1024 ? std::wstring(buffer, length) : std::wstring();
}
// Process-local only; restored when the scope ends.
struct ScopedEnv {
    const wchar_t* name;
    std::wstring previous;
    ScopedEnv(const wchar_t* variable, const std::wstring& value) : name(variable), previous(getEnv(variable))
    {
        SetEnvironmentVariableW(name, value.c_str());
    }
    ~ScopedEnv() { SetEnvironmentVariableW(name, previous.empty() ? nullptr : previous.c_str()); }
};
void touch(const std::filesystem::path& path)
{
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    std::ofstream out(path, std::ios::binary);
    out << 'x';
}
} // namespace

using namespace veyra::ngx::sm86;
using namespace veyra::engine;

int main()
{
    // Model mapping.
    check(kDlssSrModelCount == kModelLPerf + 1, "the sm86 model ids end at the settings count");
    check(srModeForModel(0) == SrMode::Off && srModeForModel(1) == SrMode::Off && srModeForModel(2) == SrMode::Off,
          "stock models 0-2 never request the mod's SR kernels");
    check(srModeForModel(kModelMInt8) == SrMode::MInt8, "model 3 is the M-INT8 precision SR mode");
    check(srModeForModel(kModelMPerf) == SrMode::MPerf, "model 4 is the M-PERF performance SR mode");
    check(srModeForModel(kModelLInt8) == SrMode::LInt8, "model 5 is the L-INT8 precision SR mode");
    check(srModeForModel(kModelLPerf) == SrMode::LPerf, "model 6 is the L-PERF performance SR mode");
    check(srModeForModel(kModelLPerf + 1) == SrMode::Off && srModeForModel(99) == SrMode::Off, "out-of-range models map to Off");
    check(Profile{}.empty() && !Profile{true, SrMode::Off}.empty() && !Profile{false, SrMode::MInt8}.empty() &&
          !Profile{false, SrMode::MPerf}.empty() && !Profile{false, SrMode::LInt8}.empty() &&
          !Profile{false, SrMode::LPerf}.empty(), "profile emptiness covers FG and SR");

    // Restart rules.
    const Profile none{}, fgOnly{true, SrMode::Off}, srM{false, SrMode::MInt8}, srMP{false, SrMode::MPerf},
        srL{false, SrMode::LInt8}, srLP{false, SrMode::LPerf};
    const Profile bothM{true, SrMode::MInt8}, bothL{true, SrMode::LInt8}, bothLP{true, SrMode::LPerf};
    check(!restartRequiredFor(false, none, false, none, false, false), "fresh: nothing wanted");
    check(!restartRequiredFor(false, none, false, bothM, false, false), "fresh: first mount before NGX init");
    check(!restartRequiredFor(false, none, true, none, true, true), "fresh after init: stock paths never restart");
    check(restartRequiredFor(false, none, true, fgOnly, false, false), "fresh after init: sm86 FG needs restart");
    check(restartRequiredFor(false, none, true, srM, false, false), "fresh after init: sm86 SR needs restart");
    check(!restartRequiredFor(true, fgOnly, true, fgOnly, false, false), "FG loaded: same profile live");
    check(!restartRequiredFor(true, fgOnly, true, none, false, false), "FG loaded: turning FG off is live");
    check(!restartRequiredFor(true, fgOnly, true, none, false, true), "FG loaded: stock SR stays untouched");
    check(restartRequiredFor(true, fgOnly, true, none, true, false), "FG loaded: stock FG conflicts with Enabled=1");
    check(restartRequiredFor(true, fgOnly, true, srM, false, false), "FG loaded: adding sm86 SR needs restart");
    check(!restartRequiredFor(true, srM, true, srM, false, false), "SR loaded: same profile live");
    check(!restartRequiredFor(true, srM, true, none, false, false), "SR loaded: turning SR off is live");
    check(!restartRequiredFor(true, srM, true, none, true, false), "SR loaded: stock FG is unaffected by Enabled=0");
    check(restartRequiredFor(true, srM, true, none, false, true), "SR loaded: stock SR conflicts with M-INT8");
    check(restartRequiredFor(true, srM, true, srL, false, false), "SR loaded: M to L needs restart");
    check(restartRequiredFor(true, srM, true, fgOnly, false, false), "SR loaded: adding sm86 FG needs restart");
    check(restartRequiredFor(true, srM, true, bothM, false, false), "SR loaded: FG needs restart even with the same SR");
    check(!restartRequiredFor(true, bothM, true, bothM, false, false), "both loaded: same profile live");
    check(!restartRequiredFor(true, bothM, true, srM, false, false), "both loaded: dropping FG is live");
    check(restartRequiredFor(true, bothM, true, srM, true, false), "both loaded: stock FG needs restart");
    check(!restartRequiredFor(true, bothM, true, fgOnly, false, false), "both loaded: dropping SR is live");
    check(restartRequiredFor(true, bothM, true, fgOnly, false, true), "both loaded: stock SR needs restart");
    check(restartRequiredFor(true, bothM, true, bothL, false, false), "both loaded: L needs restart");
    check(restartRequiredFor(true, srM, true, srMP, false, false), "SR loaded: M-INT8 to M-PERF needs restart");
    check(restartRequiredFor(true, srMP, true, srM, false, false), "SR loaded: M-PERF to M-INT8 needs restart");
    check(!restartRequiredFor(true, srMP, true, srMP, false, false), "SR loaded: same M-PERF profile live");
    check(restartRequiredFor(true, srMP, true, srLP, false, false), "SR loaded: performance tier still distinguishes M and L");
    check(restartRequiredFor(true, srL, true, srLP, false, false), "SR loaded: L-INT8 to L-PERF needs restart");
    check(!restartRequiredFor(true, srLP, true, none, false, false), "SR loaded: turning L-PERF off is live");
    check(restartRequiredFor(true, srLP, true, none, false, true), "SR loaded: stock SR conflicts with L-PERF");
    check(restartRequiredFor(true, srLP, true, fgOnly, false, false), "SR loaded: adding sm86 FG needs restart with L-PERF too");
    check(restartRequiredFor(true, bothM, true, bothLP, false, false), "both loaded: L-PERF needs restart");
    check(!restartRequiredFor(true, bothL, true, srL, false, false), "both loaded: dropping FG is live with L-INT8");
    check(restartRequiredFor(true, bothLP, true, srLP, true, false), "both loaded: stock FG needs restart with L-PERF");

    const auto tempRoot = std::filesystem::temp_directory_path() / (L"veyra-sm86-mod-tests-" + std::to_wstring(GetCurrentProcessId()));
    const auto missingRoot = tempRoot / L"missing";

    // Live state and mount refusal paths (no proxy is ever loaded here).
    {
        ScopedEnv dir(L"VEYRA_TEST_DLSSG_SM86_DIR", missingRoot.wstring());
        check(modDirectory() == missingRoot, "modDirectory follows the test override");
        setStateForTest({});
        check(!loaded() && !ngxCoreInitialized(), "fresh state");
        std::string error;
        check(prepareGraph(none, false, false, error) && error.empty(), "fresh: empty profile needs no mount");
        check(!prepareGraph(fgOnly, false, false, error), "fresh: missing payload is refused");
        check(contains(error, "缺少 dlssg_for_sm86"), "fresh: refusal names the missing component");
        check(!loaded(), "fresh: refused mount leaves the proxy unloaded");
        noteNgxCoreInitialized();
        check(ngxCoreInitialized(), "NGX init is recorded");
        error.clear();
        check(!prepareGraph(fgOnly, false, false, error) && contains(error, "重启"), "after NGX init: first mount asks for restart");
        check(!prepareGraph(srM, false, false, error), "after NGX init: SR mount is refused too");
        check(prepareGraph(none, true, true, error), "after NGX init: stock-only graph needs no mount");
        check(!loaded(), "after NGX init: still unloaded");

        setStateForTest({true, bothM, true});
        check(loaded() && ngxCoreInitialized() && loadedProfile() == bothM, "test state applies");
        error.clear();
        check(prepareGraph(bothM, false, false, error), "loaded: matching profile is accepted");
        check(!prepareGraph(bothL, false, false, error) && contains(error, "M/L"), "loaded: M/L switch asks for restart");
        check(!prepareGraph(none, true, false, error) && contains(error, "重启"), "loaded: stock FG conflict asks for restart");
        check(!prepareGraph(bothM, false, true, error) && contains(error, "重启"), "loaded: stock SR conflict asks for restart");

        setStateForTest({true, srM, true});
        check(restartRequired(fgOnly, false, false), "restartRequired reads the live state");
        setStateForTest({});
        check(!restartRequired(fgOnly, false, false), "restartRequired: fresh process can mount");
    }
    check(modDirectory().filename() == L"dlssg-sm86", "default mod directory is dlssg-sm86 under the application root");

    // INI text.
    {
        const std::string both = iniText(bothM);
        check(contains(both, "[General]\r\nEnabled=1\r\n"), "ini: FG on writes Enabled=1");
        check(contains(both, "[SuperResolution]\r\nMode=M-INT8\r\n"), "ini: M mode");
        check(contains(both, "[FrameGeneration]\r\nEngine=DLSS\r\nMaxGeneratedFrames=5\r\n"), "ini: FG frames");
        check(contains(both, "[DLSSG]\r\nOptimized=1\r\nMode=Performance\r\nPreset=A\r\n"), "ini: DLSSG keys");
        check(contains(both, "[RayReconstruction]\r\nMode=Off\r\n"), "ini: RR left off");
        check(contains(both, "[Runtime]\r\nMode=Bundled\r\n"), "ini: bundled runtime");
        check(contains(both, "[Compatibility]\r\nSpoofArchToGame=0\r\n"), "ini: no arch spoof");
        check(contains(both, "[Logging]\r\nLevel=2\r\nDirectory=dlssg_sm86\\logs\r\n"), "ini: logging");
        const std::string srOnly = iniText(srL);
        check(contains(srOnly, "[General]\r\nEnabled=0\r\n") && contains(srOnly, "Mode=L-INT8\r\n"),
              "ini: SR-only writes Enabled=0 with L-INT8");
        check(contains(iniText(srMP), "[General]\r\nEnabled=0\r\n") &&
              contains(iniText(srMP), "[SuperResolution]\r\nMode=M-PERF\r\n"),
              "ini: SR-only writes Enabled=0 with M-PERF");
        check(contains(iniText(srLP), "[General]\r\nEnabled=0\r\n") &&
              contains(iniText(srLP), "[SuperResolution]\r\nMode=L-PERF\r\n"),
              "ini: SR-only writes Enabled=0 with L-PERF");
        const std::string bothPerf = iniText(bothLP);
        check(contains(bothPerf, "[General]\r\nEnabled=1\r\n") && contains(bothPerf, "Mode=L-PERF\r\n"),
              "ini: FG on with L-PERF");
        check(contains(iniText(bothM), "Mode=M-INT8\r\n") && !contains(iniText(bothM), "PERF"),
              "ini: M-INT8 never writes a performance-tier mode");
        check(contains(iniText(none), "Mode=Off\r\n") && contains(iniText(none), "Enabled=0\r\n"), "ini: empty profile is off");
        {
            ScopedEnv level(L"VEYRA_DLSSG_SM86_LOG_LEVEL", L"3");
            check(contains(iniText(none), "[Logging]\r\nLevel=3\r\n"), "ini: log level override");
        }
        {
            ScopedEnv level(L"VEYRA_DLSSG_SM86_LOG_LEVEL", L"9");
            check(contains(iniText(none), "[Logging]\r\nLevel=2\r\n"), "ini: out-of-range log level falls back");
        }
    }

    // Payload layout and atomic INI write on a private temp dir.
    {
        std::error_code ec;
        std::filesystem::remove_all(tempRoot, ec);
        check(!payloadPresent(tempRoot), "payload: empty directory is not a payload");
        touch(tempRoot / L"version.dll");
        touch(tempRoot / L"dlssg_sm86" / L"backend" / L"sm86_backend.dll");
        check(payloadPresent(tempRoot, none), "payload: proxy + backend satisfy an empty profile");
        check(!payloadPresent(tempRoot, fgOnly) && !payloadPresent(tempRoot, srM), "payload: missing packs are detected per profile");
        touch(tempRoot / L"dlssg_sm86" / L"kernels" / L"fg_kernels.dll");
        check(!payloadPresent(tempRoot, fgOnly), "payload: FG also needs the DLSS-G runtime");
        touch(tempRoot / L"dlssg_sm86" / L"runtime" / L"nvngx_dlssg.dll");
        check(payloadPresent(tempRoot, fgOnly) && !payloadPresent(tempRoot, bothM), "payload: FG complete, SR still missing");
        touch(tempRoot / L"dlssg_sm86" / L"sr" / L"nvngx_dlss.dll");
        check(!payloadPresent(tempRoot, srM), "payload: SR also needs sr_kernels.dll");
        touch(tempRoot / L"dlssg_sm86" / L"sr" / L"sr_kernels.dll");
        check(payloadPresent(tempRoot) && payloadPresent(tempRoot, bothM) && payloadPresent(tempRoot, srL) &&
              payloadPresent(tempRoot, srMP) && payloadPresent(tempRoot, srLP) && payloadPresent(tempRoot, bothLP),
              "payload: complete tree satisfies every profile (precision and performance tiers)");

        const auto iniPath = tempRoot / L"dlssg_sm86.ini";
        std::string error;
        check(writeIniAtomic(iniPath, "first\r\n", error) && readFile(iniPath) == "first\r\n", "atomic write creates the file");
        check(writeIniAtomic(iniPath, iniText(bothM), error) && readFile(iniPath) == iniText(bothM), "atomic write replaces the file");
        check(!std::filesystem::exists(tempRoot / L"dlssg_sm86.ini.tmp"), "atomic write leaves no temp file");
    }
    {
        std::error_code ec;
        std::filesystem::remove_all(tempRoot, ec);
    }

    // Settings policy.
    {
        EnhancementSettings s;
        s.sr = true;
        s.videoSrQuality = 0;
        s.dlssSrModel = kModelMInt8;
        auto r = sm86Request(s);
        check(r.profile == srM && r.dlssSrModel == kModelMInt8 && !r.stockFg && !r.stockSr, "policy: DLSS SR model M-INT8");
        s.dlssSrModel = kModelLInt8;
        r = sm86Request(s);
        check(r.profile == srL && r.dlssSrModel == kModelLInt8 && !r.stockSr, "policy: DLSS SR model L-INT8");
        s.dlssSrModel = kModelMPerf;
        r = sm86Request(s);
        check(r.profile == srMP && r.dlssSrModel == kModelMPerf && !r.stockFg && !r.stockSr, "policy: DLSS SR model M-PERF");
        s.dlssSrModel = kModelLPerf;
        r = sm86Request(s);
        check(r.profile == srLP && r.dlssSrModel == kModelLPerf && !r.stockSr, "policy: DLSS SR model L-PERF");
        s.dlssSrModel = 1;
        r = sm86Request(s);
        check(r.profile.empty() && r.dlssSrModel == 1 && r.stockSr && !r.stockFg, "policy: stock DLSS SR model is a stock request");
        s.sr = false;
        s.dlssSrModel = kModelLInt8;
        r = sm86Request(s);
        check(r.profile.empty() && r.dlssSrModel == 0 && !r.stockSr, "policy: inactive SR model requests nothing");

        EnhancementSettings dlaa;
        dlaa.sr = false;
        dlaa.antiAlias.enabled = true;
        dlaa.antiAlias.method = AntiAliasMethod::Dlaa;
        dlaa.antiAlias.quality = 0;
        dlaa.dlssSrModel = kModelMInt8;
        r = sm86Request(dlaa);
        check(r.profile == srM && r.dlssSrModel == kModelMInt8 && !r.stockSr, "policy: DLAA uses the sm86 SR model");

        EnhancementSettings dual;
        dual.sr = true;
        dual.videoSrQuality = 2;
        dual.dualSrEnabled = true;
        dual.dualSrQuality = 0;
        dual.dlssSrModel = kModelLInt8;
        r = sm86Request(dual);
        check(r.profile == srL && r.dlssSrModel == kModelLInt8 && !r.stockSr, "policy: second DLSS SR pass uses the sm86 model");
        dual.dlssSrModel = kModelLPerf;
        r = sm86Request(dual);
        check(r.profile == srLP && r.dlssSrModel == kModelLPerf && !r.stockSr, "policy: second DLSS SR pass uses the L-PERF model");

        EnhancementSettings fg;
        fg.sr = false;
        fg.multiplier = 4;
        fg.frameGenerationBackend = FrameGenerationBackend::Dlss;
        fg.dlssgSm86 = true;
        fg.dlssgLite = true;
        r = sm86Request(fg);
        check(r.profile == fgOnly && !r.stockFg && !r.stockSr, "policy: sm86 DLSS FG");
        check(!fg.activeVideoSettings().dlssgLite, "policy: sm86 FG excludes DLSS 性能模式");
        fg.dlssgSm86 = false;
        r = sm86Request(fg);
        check(r.profile.empty() && r.stockFg && !r.stockSr, "policy: plain DLSS FG is a stock request");

        fg.frameGenerationBackend = FrameGenerationBackend::Vfg;
        fg.dlssgSm86 = true;
        fg.dlssgLite = true;
        r = sm86Request(fg);
        check(r.profile.empty() && !r.stockFg, "policy: sm86 flag is ignored for non-DLSS backends");
        check(!fg.activeVideoSettings().dlssgSm86 && !fg.activeVideoSettings().dlssgLite,
              "policy: inactive sm86/lite flags are cleared");

        fg.frameGenerationBackend = FrameGenerationBackend::Dlss;
        fg.multiplier = 1;
        fg.dlssgSm86 = true;
        r = sm86Request(fg);
        check(r.profile.empty() && !r.stockFg && !fg.activeVideoSettings().dlssgSm86, "policy: FG off ignores the sm86 flag");

        EnhancementSettings mix;
        mix.multiplier = 2;
        mix.frameGenerationBackend = FrameGenerationBackend::Dlss;
        mix.dlssgSm86 = true;
        mix.sr = true;
        mix.videoSrQuality = 0;
        mix.dlssSrModel = kModelLInt8;
        r = sm86Request(mix);
        check(r.profile == bothL && !r.stockFg && !r.stockSr, "policy: FG + SR sm86 together");
        mix.dlssgSm86 = false;
        r = sm86Request(mix);
        check(r.profile == srL && r.stockFg && !r.stockSr, "policy: stock FG with sm86 SR");

        setStateForTest({});
        check(!sm86RestartRequired(mix), "settings restart: fresh process can mount before NGX init");
        noteNgxCoreInitialized();
        check(sm86RestartRequired(mix), "settings restart: post-init sm86 request needs restart");
        check(!sm86RestartRequired(EnhancementSettings{}), "settings restart: default settings never restart");
        setStateForTest({true, bothM, true});
        check(!sm86RestartRequired(EnhancementSettings{}), "settings restart: stock settings never restart a loaded proxy");

        EnhancementSettings fgOnlySettings;
        fgOnlySettings.multiplier = 2;
        fgOnlySettings.frameGenerationBackend = FrameGenerationBackend::Dlss;
        fgOnlySettings.dlssgSm86 = true;
        check(!sm86RestartRequired(fgOnlySettings), "settings restart: dropping sm86 SR is live");
        EnhancementSettings srMOnly;
        srMOnly.sr = true;
        srMOnly.videoSrQuality = 0;
        srMOnly.dlssSrModel = kModelMInt8;
        check(!sm86RestartRequired(srMOnly), "settings restart: dropping sm86 FG is live");
        mix.dlssgSm86 = true;
        check(sm86RestartRequired(mix), "settings restart: L over loaded M needs restart");
        mix.dlssSrModel = kModelMPerf;
        check(sm86RestartRequired(mix), "settings restart: M-PERF over loaded M-INT8 needs restart");
        mix.dlssSrModel = kModelMInt8;
        check(!sm86RestartRequired(mix), "settings restart: same loaded profile with FG is live");
        EnhancementSettings stockSrWithSm86Fg = fgOnlySettings;
        stockSrWithSm86Fg.sr = true;
        stockSrWithSm86Fg.videoSrQuality = 0;
        stockSrWithSm86Fg.dlssSrModel = 0;
        check(sm86RestartRequired(stockSrWithSm86Fg), "settings restart: stock SR conflicts with loaded M-INT8");
        EnhancementSettings stockFg = fgOnlySettings;
        stockFg.dlssgSm86 = false;
        check(sm86RestartRequired(stockFg), "settings restart: stock FG conflicts with loaded Enabled=1");
        setStateForTest({});
    }

    std::printf("%s sm86 policy (%d failures)\n", failures ? "FAIL" : "PASS", failures);
    return failures ? 1 : 0;
}
