// SPDX-License-Identifier: GPL-3.0-only
/*
 * Copyright (C) 2026 Marcin SP6MI.
 */

#pragma once

#include "logger/ui/appearance_settings.h"

namespace logger {

QString panelAppearanceStyleSheet(const AppearancePanel &panel,
                                   const ResolvedPanelAppearance &appearance);

} // namespace logger
