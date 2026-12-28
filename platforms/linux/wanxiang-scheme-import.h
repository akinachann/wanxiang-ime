// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QString>
#include <QVector>

namespace wanxiang {

// Return the number of new resources. Only copy scheme sources, not the
// exporting machine's build, device identity, dictionaries or sync tree.
inline int importScheme(const QString &sourcePath, const QString &targetPath) {
    const QDir source(QFileInfo(sourcePath).canonicalFilePath());
    const QDir target(QFileInfo(targetPath).canonicalFilePath());
    if (!QFileInfo(sourcePath).isDir() || !QFileInfo(targetPath).isDir() || source == target ||
        target.path().startsWith(source.path() + '/') ||
        source.path().startsWith(target.path() + '/') || source.isRoot() || target.isRoot() ||
        source
            .entryList({QStringLiteral("*.schema.yaml")},
                       QDir::Files | QDir::NoSymLinks | QDir::CaseSensitive)
            .isEmpty()) {
        return -1;
    }
    static const QSet<QString> extensions{"yaml", "txt", "tsv", "lua", "json", "bin",
                                          "dlm",  "ico", "png", "jpg", "jpeg", "svg"};
    QStringList directories{QString()};
    QVector<QPair<QString, QString>> copies;
    while (!directories.isEmpty()) {
        const auto dir = directories.takeLast();
        const QDir root(source.filePath(dir));
        if (!root.isReadable()) {
            return -1;
        }
        const auto entries =
            root.entryInfoList(QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot | QDir::NoSymLinks);
        for (const auto &entry : entries) {
            const auto name = entry.fileName().toLower();
            if (name == "build" || name == "sync" || name.contains(".userdb") ||
                name == "user.yaml" || name == "installation.yaml" || name == "default.yaml" ||
                name == "default.custom.yaml" || name == "fcitx5.yaml" ||
                name == "fcitx5.custom.yaml") {
                continue;
            }
            const auto relative = source.relativeFilePath(entry.filePath());
            const QFileInfo dest(target.filePath(relative));
            if (dest.isSymLink() || (dest.exists() && dest.isDir() != entry.isDir())) {
                return -1;
            }
            if (entry.isDir()) {
                directories.append(relative);
            } else if (!dest.exists() && entry.isFile() &&
                       extensions.contains(entry.suffix().toLower())) {
                copies.append({entry.filePath(), dest.filePath()});
            }
        }
    }
    for (const auto &[from, to] : copies) {
        if (!target.mkpath(QFileInfo(to).absolutePath()) || !QFile::copy(from, to)) {
            return -1;
        }
    }
    return static_cast<int>(copies.size());
}

} // namespace wanxiang
