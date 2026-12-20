// dlssg_for_sm86 ("DLSS 4.5 · 30系优化版") shell bridge: dropdown entries, the
// restart staging when the NGX core already exists, declining/accepting the
// restart, and the preference/session restore a real restart performs.
// Phase 1 runs on a fresh profile directory; "--restore <same profile>" is the
// second launch in a new process and checks what came back from disk.
#include "../../src/ui/QmlPlayerBridge_p.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <filesystem>
#include <iostream>
#include <memory>

namespace veyra::ui {
namespace {
struct Checks {
    int failures = 0;
    bool operator()(bool ok, const char* label) {
        std::cout << (ok ? "PASS " : "FAIL ") << label << '\n';
        if (!ok) ++failures;
        return ok;
    }
};

bool persistedSm86(const QString& profile)
{
    QFile file(QDir(profile).filePath(QStringLiteral("qml-preferences.v1.json")));
    if (!file.open(QIODevice::ReadOnly)) return false;
    const auto doc = QJsonDocument::fromJson(file.readAll());
    return doc.object().value(QStringLiteral("dlssgSm86")).toBool();
}
} // namespace

struct Sm86BridgeTest {
    static int choices(QmlPlayerBridge& bridge)
    {
        Checks check;
        bool fgRow = false;
        for (const auto& entry : bridge.fgBackendChoices()) {
            const auto row = entry.toMap();
            if (row.value("id").toString() == QLatin1String("dlsssm86"))
                fgRow = row.value("label").toString() == QStringLiteral("DLSS 4.5 · 30系优化版（INT8 加速 · 2X～6X）");
        }
        check(fgRow, "补帧方式 offers DLSS 4.5 · 30系优化版（INT8 加速 · 2X～6X）");
        const auto models = bridge.dlssSrModelChoices();
        const auto field = [&models](qsizetype i, const char* key) {
            return i < models.size() ? models.at(i).toMap().value(QLatin1String(key)).toString() : QString{};
        };
        check(models.size() == qsizetype(engine::kDlssSrModelCount) && models.size() == 7,
              "DLSS 模型 lists seven entries (three stock + four 30系 optimized)");
        check(field(0, "id") == QLatin1String("0") && field(0, "label") == QStringLiteral("DLSS 4 · 经典稳定版（K · 省显卡）") &&
              field(1, "id") == QLatin1String("1") && field(1, "label") == QStringLiteral("DLSS 4.5 · 新一代高清版（M · 鬼影更少）") &&
              field(2, "id") == QLatin1String("2") && field(2, "label") == QStringLiteral("DLSS 4.5 · 低清强化版（L · 适合 720p/1080p）"),
              "official DLSS models keep their ids and labels");
        check(field(3, "id") == QLatin1String("3") && field(3, "label") == QStringLiteral("DLSS 4.5 · 30系优化版（M · INT8 精准 · 鬼影更少）") &&
              field(4, "id") == QLatin1String("4") && field(4, "label") == QStringLiteral("DLSS 4.5 · 30系优化版（M · INT8 性能 · 加速更强）") &&
              field(5, "id") == QLatin1String("5") && field(5, "label") == QStringLiteral("DLSS 4.5 · 30系优化版（L · INT8 精准 · 适合 720p/1080p）") &&
              field(6, "id") == QLatin1String("6") && field(6, "label") == QStringLiteral("DLSS 4.5 · 30系优化版（L · INT8 性能 · 适合 720p/1080p）"),
              "DLSS 模型 lists the four 30系优化版 INT8 models (M/L precision and performance)");
        return check.failures ? 1 : 0;
    }

    static int phase1(QmlPlayerBridge& bridge, const QString& profile)
    {
        Checks check;
        auto& state = *bridge.impl_;
        const auto capability = bridge.effectCapabilities().value(QStringLiteral("dlsssm86")).toMap();
        if (!capability.value("available").toBool()) {
            std::cout << "SKIP dlsssm86 unavailable on this machine or package: "
                      << capability.value("reason").toString().toStdString() << '\n';
            return 0;
        }
        const auto pending = [&] { return state.facade.pendingSettings(); };
        QSignalSpy restart(&bridge, &QmlPlayerBridge::sm86RestartSuggested);

        check(bridge.fgBackendName() == QLatin1String("dlss") && bridge.settings().multiplier == 1u &&
              !bridge.settings().dlssgSm86, "fresh profile starts on stock DLSS with frame generation off");
        check(state.chain.firstOf(engine::EffectType::FrameGeneration) != nullptr,
              "default list chain has a frame generation node");

        // First selection before this process ever initialized NGX: applied
        // directly; the proxy mounts together with the first graph that needs it.
        bridge.setFgBackendName(QStringLiteral("dlsssm86"));
        check(bridge.fgBackendName() == QLatin1String("dlsssm86") && bridge.settings().dlssgSm86 &&
              bridge.settings().frameGenerationBackend == engine::FrameGenerationBackend::Dlss && pending().dlssgSm86,
              "selecting dlsssm86 on a fresh process applies directly");
        check(state.prefs.value(QStringLiteral("dlssgSm86")).toBool() && persistedSm86(profile),
              "dlssgSm86 preference is persisted to disk");
        check(!state.sm86Stage.has_value() && restart.count() == 0,
              "no stage and no restart prompt before NGX exists");

        bridge.setFgMultiplier(2);
        check(bridge.settings().multiplier == 2u && bridge.fgMultiplier() == 2, "2X DLSS frame generation enabled");
        {
            const auto request = engine::sm86Request(bridge.settings());
            check(request.profile.fg && request.profile.sr == ngx::sm86::SrMode::Off &&
                  !request.stockFg && !request.stockSr && !request.restartRequired(),
                  "settings request the INT8 frame-generation profile without a restart");
        }
        check(!state.sm86Stage.has_value() && restart.count() == 0,
              "enabling 2X on a fresh process is not staged");

        // From here on the NGX core already exists in this process.
        ngx::sm86::noteNgxCoreInitialized();
        check(ngx::sm86::ngxCoreInitialized(), "NGX core marked initialized");

        bridge.setFgBackendName(QStringLiteral("dlss"));
        check(bridge.fgBackendName() == QLatin1String("dlss") && !bridge.settings().dlssgSm86 &&
              bridge.settings().multiplier == 2u && !state.prefs.value(QStringLiteral("dlssgSm86")).toBool() &&
              !persistedSm86(profile),
              "deselecting to stock DLSS applies directly and clears the preference");
        check(!state.sm86Stage.has_value() && restart.count() == 0, "deselecting to stock is not staged");

        // Selecting the proxy after NGX exists cannot mount mid-process: staged
        // for the next launch and one restart prompt is raised.
        bridge.setFgBackendName(QStringLiteral("dlsssm86"));
        check(restart.count() == 1, "selecting dlsssm86 after NGX init raises sm86RestartSuggested once");
        check(state.sm86Stage.has_value() && bridge.fgBackendName() == QLatin1String("dlsssm86") &&
              bridge.settings().dlssgSm86 && bridge.settings().multiplier == 2u &&
              state.prefs.value(QStringLiteral("dlssgSm86")).toBool() && persistedSm86(profile),
              "staged selection is shown and persisted to preferences");
        check(engine::sm86RestartRequired(bridge.settings()), "staged settings request a restart");

        // Further edits that belong to the same staged profile do not ask again.
        bridge.setSrEnabled(true);
        bridge.setVideoSrQuality(0);
        bridge.setDlssSrModel(3);
        check(restart.count() == 1, "further edits while staged do not raise a second prompt");
        check(state.sm86Stage.has_value() && bridge.settings().dlssSrModel == 3u &&
              bridge.settings().videoSrQuality == 0u && bridge.settings().sr,
              "DLSS 4.5 30系优化版 M 精准 (INT8) selected while staged");
        {
            const auto request = engine::sm86Request(bridge.settings());
            check(request.profile.fg && request.profile.sr == ngx::sm86::SrMode::MInt8 && request.restartRequired(),
                  "staged settings request FG + INT8 M precision super-resolution");
        }
        bridge.setDlssSrModel(4);
        {
            const auto request = engine::sm86Request(bridge.settings());
            check(bridge.settings().dlssSrModel == 4u && request.profile.sr == ngx::sm86::SrMode::MPerf &&
                  request.profile.fg && restart.count() == 1 && state.sm86Stage.has_value(),
                  "DLSS 4.5 30系优化版 M 性能 (INT8) switches the staged profile to M-PERF");
        }
        bridge.setDlssSrModel(5);
        {
            const auto request = engine::sm86Request(bridge.settings());
            check(bridge.settings().dlssSrModel == 5u && request.profile.sr == ngx::sm86::SrMode::LInt8 &&
                  request.profile.fg && restart.count() == 1 && state.sm86Stage.has_value(),
                  "DLSS 4.5 30系优化版 L 精准 (INT8) switches the staged profile to L-INT8");
        }
        bridge.setDlssSrModel(6);
        {
            const auto request = engine::sm86Request(bridge.settings());
            check(bridge.settings().dlssSrModel == 6u && request.profile.sr == ngx::sm86::SrMode::LPerf &&
                  request.profile.fg && restart.count() == 1 && state.sm86Stage.has_value(),
                  "DLSS 4.5 30系优化版 L 性能 (INT8) switches the staged profile to L-PERF");
        }

        // Declining the restart restores what was live before the first staged edit.
        bridge.cancelSm86Restart();
        check(!state.sm86Stage.has_value() && bridge.fgBackendName() == QLatin1String("dlss") &&
              !bridge.settings().dlssgSm86 && bridge.settings().multiplier == 2u &&
              bridge.settings().dlssSrModel == 0u && bridge.settings().videoSrQuality == 2u && !bridge.settings().sr,
              "cancel restores the last live settings");
        check(!state.prefs.value(QStringLiteral("dlssgSm86")).toBool() && !persistedSm86(profile),
              "cancel restores the dlssgSm86 preference on disk");
        bridge.cancelSm86Restart();
        check(bridge.fgBackendName() == QLatin1String("dlss"),
              "cancel without a pending stage is a no-op");

        // Accepting persists the staged profile for the next launch.
        restart.clear();
        bridge.setFgBackendName(QStringLiteral("dlsssm86"));
        check(restart.count() == 1 && state.sm86Stage.has_value(),
              "re-selecting after cancel stages again and asks again");
        check(bridge.confirmSm86Restart(), "confirmSm86Restart accepts the staged profile");
        check(!state.sm86Stage.has_value() && bridge.fgBackendName() == QLatin1String("dlsssm86") &&
              persistedSm86(profile),
              "confirm keeps the staged choice persisted for the next launch");
        return check.failures ? 1 : 0;
    }

    // Second process, same data directory: the accepted profile must come back
    // from the preferences and the saved session and mount on the first graph.
    static int restore(QmlPlayerBridge& bridge, const QString& profile)
    {
        Checks check;
        auto& state = *bridge.impl_;
        const auto capability = bridge.effectCapabilities().value(QStringLiteral("dlsssm86")).toMap();
        if (!capability.value("available").toBool()) {
            std::cout << "SKIP dlsssm86 unavailable on this machine or package\n";
            return 0;
        }
        check(bridge.fgBackendName() == QLatin1String("dlsssm86") && bridge.settings().dlssgSm86 &&
              bridge.settings().frameGenerationBackend == engine::FrameGenerationBackend::Dlss,
              "restart restores DLSS 4.5 · 30系优化版 frame generation from preferences");
        check(bridge.settings().multiplier == 2u && bridge.fgMultiplier() == 2,
              "restart restores the 2X multiplier from the saved session");
        {
            const auto request = engine::sm86Request(bridge.settings());
            check(request.profile.fg && request.profile.sr == ngx::sm86::SrMode::Off && !request.restartRequired(),
                  "restored profile mounts on the first graph of the new process");
        }
        check(!state.sm86Stage.has_value(), "first-use mount needs no restart prompt");
        check(persistedSm86(profile), "dlssgSm86 preference still on disk");
        return check.failures ? 1 : 0;
    }
};
} // namespace veyra::ui

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    const auto args = app.arguments();
    const bool restore = args.size() == 3 && args.at(1) == QLatin1String("--restore");
    if (!restore && args.size() != 2) return 2;
    const auto profile = restore ? args.at(2) : args.at(1);
    if (!QDir::isAbsolutePath(profile)) return 2;
    if (restore) {
        if (!QDir(profile).exists()) return 2;
    } else if (QDir(profile).exists() || !QDir().mkpath(profile)) {
        return 2;
    }
    auto engine = std::make_unique<veyra::engine::EngineController>();
    veyra::ui::QmlPlayerBridge bridge(*engine, std::filesystem::path(profile.toStdWString()));
    if (restore) return veyra::ui::Sm86BridgeTest::restore(bridge, profile);
    if (const int rc = veyra::ui::Sm86BridgeTest::choices(bridge); rc) return rc;
    return veyra::ui::Sm86BridgeTest::phase1(bridge, profile);
}
