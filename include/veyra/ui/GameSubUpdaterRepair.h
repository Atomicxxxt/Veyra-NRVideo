#pragma once

#include "veyra/base/PortableFiles.h"

#include <QCryptographicHash>
#include <QByteArray>
#include <QByteArrayView>
#include <QIODevice>
#include <QSaveFile>
#include <QString>

#include <filesystem>
#include <string_view>

namespace veyra::ui {

// The 2.2.5 subtitle updater only accepts the hosts listed in its HOSTS table,
// so a GameSub folder carried over from 2.2.5 rejects every action under a
// 2.2.6 host. Rewrites that single line in place, but only for the two shipped
// 2.2.5 copies (CRLF and LF) that match the recorded SHA-256 digests.
// Returns 1 after a successful save, 2 when saving failed (retried next
// launch), 0 when nothing needed to be done.
inline int repairLegacyGameSubUpdater(const std::filesystem::path& root, std::string_view hostVersion) {
    if (hostVersion != "2.2.6") return 0;
    if (!portable::plainPath(root, true)) return 0;

    std::error_code error;
    const auto versionFile = std::filesystem::status(root / L"update-version.json", error);
    if (!(versionFile.type() == std::filesystem::file_type::not_found
          || (versionFile.type() == std::filesystem::file_type::none && !error))) return 0;

    if (!portable::plainPath(root / L"engine.json", false)) return 0;
    if (!portable::plainPath(root / L"runtime", true)) return 0;
    if (!portable::plainPath(root / L"runtime" / L"python.exe", false)) return 0;
    if (!portable::plainPath(root / L"app", true)) return 0;
    if (!portable::plainPath(root / L"app" / L"gamesub", true)) return 0;
    const auto script = root / L"app" / L"gamesub" / L"update_manager.py";
    if (!portable::plainPath(script, false)) return 0;

    const auto size = std::filesystem::file_size(script, error);
    if (error || (size != 0x4237 && size != 0x40ba)) return 0;

    const auto original = portable::readSmallFile(script, 0x4237);
    if (original.empty()) return 0;
    const auto digest = QCryptographicHash::hash(
        QByteArray::fromStdString(original), QCryptographicHash::Sha256).toHex();
    if (digest != "f322f792572c47a5719f2d0d951e7c15136a61bd17460738465608533f1b2da8"
        && digest != "282b8d22d21ce5563f7e025bd3671c83ae4879ddd7e45c58561333bcc700e952") return 0;

    static constexpr char legacyHosts[] = "HOSTS = frozenset(('2.2.2', '2.2.4', '2.2.5'))";
    static constexpr char currentHosts[] = "HOSTS = frozenset(('2.2.2', '2.2.4', '2.2.5', '2.2.6'))";
    QByteArray updated = QByteArray::fromStdString(original);
    updated.replace(QByteArrayView(legacyHosts, sizeof(legacyHosts) - 1),
                    QByteArrayView(currentHosts, sizeof(currentHosts) - 1));

    QSaveFile save(QString::fromStdWString(script.wstring()));
    save.setDirectWriteFallback(false);
    if (!save.open(QIODevice::WriteOnly)) return 2;
    if (save.write(updated) != updated.size()) return 2;
    // Another process may have replaced the script while the new copy was
    // being written; committing then would discard its change.
    if (portable::readSmallFile(script, 0x4237) != original) return 0;
    return save.commit() ? 1 : 2;
}

} // namespace veyra::ui
