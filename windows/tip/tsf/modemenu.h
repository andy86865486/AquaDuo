// The taskbar indicator's right-click menu (切換到中文／英文, 設定…), drawn in the Windows mode's light or dark - the
// taskbar's, as the 中/英 icon is - rather than in the menu colors of the app it opens in.  The indicator calls into
// whichever app is being typed in, and apps differ: Chromium and Electron ones (Brave, Claude) ask for dark menus, most
// others get light ones, so the same menu came up white in one app and dark in the next.
// High contrast keeps the plain system menu, in the system's high-contrast colors.
#pragma once
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <vector>

namespace aqtsf {

struct MenuEntry { UINT id; const wchar_t* text; };   // id 0: a separator

// Shows the menu at `at` (screen coordinates; TrackPopupMenuEx's alignment flags in `align`) and returns the chosen
// entry's id, 0 when the menu was dismissed.  Modal, as TrackPopupMenuEx is.
UINT show_mode_menu(const std::vector<MenuEntry>& entries, POINT at, UINT align, bool dark);

}  // namespace aqtsf
