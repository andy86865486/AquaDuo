// Whether a program fills a screen, a game above all: the engine then gives way (windows/docs/compute-device-spec.md §5.4)
// and 英文模式也補 shows nothing over it (punctuation-composition-spec.md §9.2).
#pragma once

namespace aqw {

struct FullScreen {
    bool any = false;                // one is running, on any screen, whatever is in front
    bool front = false;              // it is the program in front
};
// What Windows says (SHQueryUserNotificationState), checked against the windows there are: QUNS_BUSY also comes up while a
// see-through window lies over the screen - a recorder's or a game overlay's, or the one a program that works the screen
// puts there - and the person is in an ordinary window under it.
FullScreen full_screen();

}  // namespace aqw
