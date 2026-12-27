// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QImage>
#include <QString>

struct ModInfo {
    QString name;
    QString version;
    QImage icon;
};

/// Reads a mod's name, version and icon from its jar. Safe to call from any thread.
ModInfo readModInfo(const QString& jarPath);
