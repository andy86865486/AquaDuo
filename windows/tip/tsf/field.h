// What kind of field the caret is in, as far as an app tells: whether what is typed there may be learned, and whether it
// may even be read for a suggestion.
//
// Chromium (read 2026-12-22): ui/base/ime/win/tsf_input_scope.cc marks both a password field and one whose text should
// not be learned IS_PRIVATE, and nothing else; tsf_bridge.cc also disables the password field's context
// (GUID_COMPARTMENT_KEYBOARD_DISABLED, GUID_COMPARTMENT_EMPTYCONTEXT), which tells the two apart.  "Not to be learned" is
// every field of a private window - and in Brave every field of every web page, while it blocks Windows Recall (its
// default: brave-core's patch of WebContentsImpl::ShouldDoLearning).
#pragma once
#include "globals.h"

namespace aqtsf {

struct Field {
    bool secret = false;             // a password: not read, nothing suggested, nothing learned
    bool unlearned = false;          // marked IS_PASSWORD or IS_PRIVATE: nothing is learned
    bool own_use = false;            // an address bar, a number: it completes for itself, or there is nothing to complete
};
Field field_at_caret(TfEditCookie ec, ITfContext* ctx);
// A Chromium window's own field (the address bar, find in page), not one in a web page.  False in any other app.
bool browser_field(TfEditCookie ec, ITfContext* ctx);

}  // namespace aqtsf
