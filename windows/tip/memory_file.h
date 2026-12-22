// The personal memory's file (personal_memory.v2.tsv, windows/engine/memory.h) as the settings window's 「管理個人記憶」
// shows it and takes rows out of it (windows/docs/personal-memory-manager-spec.md).  Only the lines asked for go: every
// other one stays byte for byte, those nobody understands among them.  The engine's own lock, and its way of replacing
// the file, so neither loses what the other writes.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace aqtip {

struct MemoryRow {
    std::string text, typed;         // what it is found by again: the first two fields, as they are in the file
    std::wstring word, keys;         // shown: the text, and the keys as bopomofo
    double count = 0; int64_t last = 0;
};
std::wstring memory_file_path();     // of this user; "" when there is no profile folder
// The rows in the file's order.  No file is no rows; false when there is one that cannot be read.
bool read_memory_file(const std::wstring& path, std::vector<MemoryRow>* rows);
// Reads the file again under the lock and takes out the lines with these texts and keys.  False when it could not be
// written: then it is as it was.
bool remove_from_memory_file(const std::wstring& path, const std::vector<MemoryRow>& rows);
// The keys as they were typed, wrong ones too: ㄏㄨㄟˋㄧˋ, no mark for a first tone
std::wstring keys_as_bopomofo(const std::string& keys);
// 今天 20:44, 昨天 20:44, 12/20 20:44, 2025/12/20; now and the time are Unix seconds, shown in local time
std::wstring memory_time_text(int64_t t, int64_t now);

}  // namespace aqtip
