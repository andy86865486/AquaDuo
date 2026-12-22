#include "identity.h"
#include <aclapi.h>
#include <sddl.h>
#include <cstdint>
#include <vector>

namespace aqtip {
namespace {
std::vector<uint8_t> token_info(TOKEN_INFORMATION_CLASS c) {
    HANDLE tok = nullptr; std::vector<uint8_t> buf;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) return buf;
    DWORD len = 0; GetTokenInformation(tok, c, nullptr, 0, &len);
    if (len) { buf.resize(len); if (!GetTokenInformation(tok, c, buf.data(), len, &len)) buf.clear(); }
    CloseHandle(tok); return buf;
}
// The same file, however the two paths are written (relative, short names, through a junction).
bool same_file(const std::wstring& a, const std::wstring& b) {
    if (CompareStringOrdinal(a.c_str(), (int)a.size(), b.c_str(), (int)b.size(), TRUE) == CSTR_EQUAL) return true;
    auto id = [](const std::wstring& p, BY_HANDLE_FILE_INFORMATION* i) {
        HANDLE f = CreateFileW(p.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr); if (f == INVALID_HANDLE_VALUE) return false;
        const bool ok = GetFileInformationByHandle(f, i) != 0; CloseHandle(f); return ok;
    };
    BY_HANDLE_FILE_INFORMATION x{}, y{};
    return id(a, &x) && id(b, &y) && x.dwVolumeSerialNumber == y.dwVolumeSerialNumber && x.nFileIndexHigh == y.nFileIndexHigh && x.nFileIndexLow == y.nFileIndexLow;
}
}  // namespace

std::wstring user_sid() {
    const auto user = token_info(TokenUser); LPWSTR s = nullptr;
    if (user.empty() || !ConvertSidToStringSidW(((const TOKEN_USER*)user.data())->User.Sid, &s)) return {};
    const std::wstring sid = s; LocalFree(s); return sid;
}
std::wstring engine_pipe_name() { const std::wstring sid = user_sid(); return sid.empty() ? sid : L"\\\\.\\pipe\\AquaTypeEngine-" + sid; }

bool may_start_engine() {
    const auto level = token_info(TokenIntegrityLevel), elevation = token_info(TokenElevation), type = token_info(TokenElevationType);
    if (level.empty() || elevation.size() < sizeof(TOKEN_ELEVATION) || type.size() < sizeof(TOKEN_ELEVATION_TYPE)) return false;
    const PSID label = ((const TOKEN_MANDATORY_LABEL*)level.data())->Label.Sid;
    const DWORD rid = *GetSidSubAuthority(label, *GetSidSubAuthorityCount(label) - 1);
    if (rid < SECURITY_MANDATORY_MEDIUM_RID || rid >= SECURITY_MANDATORY_SYSTEM_RID) return false;
    if (rid < SECURITY_MANDATORY_HIGH_RID && !((const TOKEN_ELEVATION*)elevation.data())->TokenIsElevated) return true;
    return *(const TOKEN_ELEVATION_TYPE*)type.data() == TokenElevationTypeDefault;      // no lower level to start it at
}

bool engine_pipe_trusted(HANDLE h, const std::wstring& exe) {
    const auto user = token_info(TokenUser); if (user.empty()) return false;
    PSID owner = nullptr; PSECURITY_DESCRIPTOR sd = nullptr;
    if (GetSecurityInfo(h, SE_KERNEL_OBJECT, OWNER_SECURITY_INFORMATION, &owner, nullptr, nullptr, nullptr, &sd) != ERROR_SUCCESS) return false;
    const bool mine = owner && EqualSid(owner, ((const TOKEN_USER*)user.data())->User.Sid); LocalFree(sd);
    if (!mine) return false;
    ULONG pid = 0; if (exe.empty() || !GetNamedPipeServerProcessId(h, &pid)) return true;
    HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!proc) return true;                                          // a sandboxed app may not look; the owner is checked
    wchar_t path[2 * MAX_PATH]; DWORD n = 2 * MAX_PATH;
    const bool same = QueryFullProcessImageNameW(proc, 0, path, &n) && same_file(std::wstring(path, n), exe);
    CloseHandle(proc); return same;
}

}  // namespace aqtip
