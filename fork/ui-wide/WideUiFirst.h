// The wide display's generated UI headers (ADR 47), included ahead of upstream's UI sources in DefaultUIWide.cpp and
// actions_wide.cpp. Their include guards are the same as upstream's, so upstream's round-layout headers are then skipped,
// and the one eez-flow.h that both sets include is this one. eez-flow.h itself has only #pragma once, which works per
// file, so every header that includes it must be here.
#pragma once

#include "eez/actions.h"
#include "eez/fonts.h"
#include "eez/images.h"
#include "eez/screens.h"
#include "eez/structs.h"
#include "eez/styles.h"
#include "eez/ui.h"
#include "eez/vars.h"

#include <display/drivers/Driver.h>

namespace wide_ui {
// What slides in the profile picker: the profile's picture (chart_preview, simple_preview) and its name below. Both as placed in
// the EEZ project; the buttons beside them stay still.
constexpr FrameArea PROFILE_AREAS[] = {{104, 30, 164, 164}, {94, 200, 184, 24}};
} // namespace wide_ui
