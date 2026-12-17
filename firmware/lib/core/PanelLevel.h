// Whether the panel is dimmed below its safe brightness floor: faces draw crisp one-pixel lines then, because a smooth
// anti-aliased edge turns into dithered speckle at those levels. Set by main.cpp when it applies the brightness.
#pragma once

namespace ultime {
inline volatile bool panelDimmed = false;
}
