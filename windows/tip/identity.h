// Who this process runs as, and what follows from it: the name of the engine's pipe, whether a pipe is the engine's own,
// and whether this process may start the engine.  Shared by the text service, the engine and the settings app, so that
// all three go by the same rules.
//
// The text service is loaded into every app, elevated and sandboxed ones too, and into the sign-in, lock and UAC screens,
// where it runs as SYSTEM.  After 會意注音 (Huiyi) commit 9a2d136, by irisgameparadise.
#pragma once
#include <string>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

namespace aqtip {

std::wstring user_sid();                      // "S-1-5-21-..."; empty when it cannot be read
// \\.\pipe\AquaTypeEngine-<SID>: the SID and not the name, which another account can have had, and which the owner of a
// pipe cannot be compared with.  Empty when there is no SID: then there is no engine.
std::wstring engine_pipe_name();
// The engine runs with the rights of the process that starts it, so only one at the user's ordinary level does: not an
// elevated one (the engine would run as administrator, for every app), nor a low-integrity or AppContainer one, nor
// SYSTEM.  Those connect to the engine that the sign-in start or another app brought up.  An account without an
// ordinary level of its own (the built-in Administrator, or UAC turned off) starts it at the one it has.
bool may_start_engine();
// Whether the pipe behind h was created by this user: another account can create a pipe of the engine's name first, and
// would be sent the keys.  exe, unless empty: also, where this process may look, that the program serving it is that one.
bool engine_pipe_trusted(HANDLE h, const std::wstring& exe);

}  // namespace aqtip
