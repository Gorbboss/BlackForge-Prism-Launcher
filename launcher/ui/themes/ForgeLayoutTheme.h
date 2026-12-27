// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "FusionTheme.h"

/// Built-in default theme: left navigation rail, instance cards and an orange accent.
class ForgeLayoutTheme : public FusionTheme {
   public:
    ~ForgeLayoutTheme() override = default;

    QString id() override;
    QString name() override;
    QString tooltip() override;
    bool hasStyleSheet() override;
    QString appStyleSheet() override;
    QPalette colorScheme() override;
    double fadeAmount() override;
    QColor fadeColor() override;
    LogColors logColorScheme() override;
    QStringList searchPaths() override;
};
