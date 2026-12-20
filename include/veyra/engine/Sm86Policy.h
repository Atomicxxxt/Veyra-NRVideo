#pragma once
// Settings-level dlssg_for_sm86 policy shared by the graph description (mount
// profile), the UI bridge (restart staging) and their tests.
#include "veyra/engine/EnhancementSettings.h"
#include "veyra/ngx/Sm86Mod.h"

namespace veyra::engine {

struct Sm86Request {
    ngx::sm86::Profile profile;
    // Active DLSS SR model when a DLSS SR pass is requested, else 0.
    uint32_t dlssSrModel = 0;
    // The request also asks for a stock DLSS-G / DLSS SR runtime that a mounted
    // proxy would replace (stock SR = a DLSS SR pass with model 0-2).
    bool stockFg = false;
    bool stockSr = false;
    bool restartRequired() const { return ngx::sm86::restartRequired(profile, stockFg, stockSr); }
};

inline Sm86Request sm86Request(const EnhancementSettings& settings)
{
    const auto active = settings.activeVideoSettings();
    const bool dlssFg = active.multiplier > 1 && active.frameGenerationBackend == FrameGenerationBackend::Dlss;
    // activeVideoSettings() resets dlssSrModel when no DLSS SR pass is requested,
    // so model 0-2 alone would read "SR off" as a stock-model request.
    const bool dlssSr = settings.usesDlaa() ||
        (settings.sr && (settings.videoSrQuality == 0 || (settings.dualSrEnabled && settings.dualSrQuality == 0)));
    Sm86Request request;
    request.dlssSrModel = dlssSr ? active.dlssSrModel : 0;
    request.profile = {dlssFg && active.dlssgSm86, ngx::sm86::srModeForModel(request.dlssSrModel)};
    request.stockFg = dlssFg && !active.dlssgSm86;
    request.stockSr = dlssSr && active.dlssSrModel < ngx::sm86::kModelFirstSm86;
    return request;
}

inline bool sm86RestartRequired(const EnhancementSettings& settings)
{
    return sm86Request(settings).restartRequired();
}

} // namespace veyra::engine
