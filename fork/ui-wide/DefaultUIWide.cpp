// Builds upstream's DefaultUI against the wide display's generated UI code (ADR 47), so that one DefaultUI drives both
// layouts. fork/scripts/ci/check_wide_ui.py checks that what the two layouts must share (screens, variables, actions)
// is the same.
#include "WideUiFirst.h"

#include <display/ui/default/DefaultUI.cpp>
