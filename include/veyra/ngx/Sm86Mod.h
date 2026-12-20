#pragma once
// Mount of the third-party dlssg_for_sm86 (sdli1995, MIT) proxy for the
// "DLSS 4.5 30系优化版" choices. The mod is used as shipped: Veyra writes its
// INI in dlssg-sm86\, loads version.dll from there before the NGX core is
// initialized for the first time, and the mod redirects NGX's DLSS / DLSS-G
// runtimes itself. It cannot be mounted once the NGX core is already in the
// process, so callers ask restartRequired() first and rebuild through a
// restart instead of hot-swapping.
#include <cstdint>
#include <filesystem>
#include <string>

namespace veyra::ngx::sm86 {

// dlssSrModel ids 3..6 select the mod's INT8 kernels
// (EnhancementSettings::kDlssSrModelCount): the high-fidelity precision tier
// (M-INT8 / L-INT8) and the distilled performance tier (M-PERF / L-PERF) for
// presets M and L. Stock models 0..2 never touch the mod.
inline constexpr uint32_t kModelFirstSm86 = 3;
inline constexpr uint32_t kModelMInt8 = 3;
inline constexpr uint32_t kModelMPerf = 4;
inline constexpr uint32_t kModelLInt8 = 5;
inline constexpr uint32_t kModelLPerf = 6;

enum class SrMode { Off = 0, MInt8 = 1, MPerf = 2, LInt8 = 3, LPerf = 4 };

struct Profile {
    bool fg = false;
    SrMode sr = SrMode::Off;
    bool operator==(const Profile&) const = default;
    bool empty() const { return !fg && sr == SrMode::Off; }
};

std::filesystem::path modDirectory();
// Payload shipped in the package: proxy, backend and both runtime kernel packs.
bool payloadPresent(const std::filesystem::path& directory);
bool payloadPresent(const std::filesystem::path& directory, const Profile& profile);
inline SrMode srModeForModel(uint32_t model)
{
    switch (model) {
    case kModelMInt8: return SrMode::MInt8;
    case kModelMPerf: return SrMode::MPerf;
    case kModelLInt8: return SrMode::LInt8;
    case kModelLPerf: return SrMode::LPerf;
    default: return SrMode::Off;
    }
}

// Once the NGX core is initialized in this process the proxy can no longer
// hook it: a later mount needs a fresh process.
void noteNgxCoreInitialized();
bool ngxCoreInitialized();
bool loaded();
Profile loadedProfile();

bool restartRequiredFor(bool loaded, const Profile& loadedProfile, bool ngxInitialized,
                        const Profile& want, bool stockDlssFg, bool stockDlssSr);
bool restartRequired(const Profile& want, bool stockDlssFg, bool stockDlssSr);

std::string iniText(const Profile& profile);
bool writeIniAtomic(const std::filesystem::path& path, const std::string& text, std::string& error);

// Mounts the mod on first use. `want` is this graph's profile; `stockDlssFg` /
// `stockDlssSr` say the graph also asks for a stock DLSS runtime the mod would
// replace. Refuses a profile that conflicts with the loaded mod.
bool prepareGraph(const Profile& want, bool stockDlssFg, bool stockDlssSr, std::string& error);

struct TestState {
    bool loaded = false;
    Profile profile;
    bool ngxInitialized = false;
};
void setStateForTest(const TestState& state);

} // namespace veyra::ngx::sm86
