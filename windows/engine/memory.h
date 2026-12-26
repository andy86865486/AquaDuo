// The personal memory, as Sources/AquaTypeEngine/PersonalMemory.swift keeps it (see that file for the reasoning behind
// every rule): exact recall under the typed and the clean keys, fusion by reading, corrections and demotion from the
// commit stream, one file (personal_memory.v2.tsv) re-read under an exclusive lock before every write and replaced
// atomically.  The Windows parts: LockFileEx on a lock file beside it, MoveFileEx over the old file, the file's index
// and write time as its identity.
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

namespace aqw {

struct MemoryRecord {
    std::string text, typed_keys, clean_keys;
    std::vector<int32_t> readings;
    double count = 1; int64_t last_seen = 0;
    double objection = -1;                       // see PersonalMemoryStore::objection; below 0: not known
};

class PersonalMemoryStore {
public:
    static constexpr double confirmed_count = 2;
    static constexpr int min_fusion_readings = 2, display_per_key = 3, max_rows = 4000;
    static constexpr int64_t correction_window = 60;

    explicit PersonalMemoryStore(const std::string& state_dir);
    const std::vector<MemoryRecord>& rows() const { return rows_; }
    double support(const MemoryRecord& r, int64_t now) const;
    static bool consistent(const std::string& text, const std::vector<int32_t>& readings);
    void record(const std::string& text, const std::string& typed, const std::string& clean, const std::vector<int32_t>& readings, int64_t now, double objection = -1);
    double count(const std::string& typed, const std::string& text) const;
    void retract(const std::string& typed, const std::string& text);
    void demote(const std::string& keys, const std::string& chosen);
    void note_outcome(const std::string& client, const std::string& typed, const std::string& text, int64_t now);
    std::vector<std::string> exact_recall(const std::string& keys, int64_t now) const;
    // One of the model's sentences, best first; its score is a log probability.
    struct Row { std::vector<char32_t> chars; std::vector<int32_t> readings; double score = 0; };
    // The model's objection to these characters at a place: how far the best of its sentences with them is behind its first.
    // 0: its own choice; not_in_list: none of them has them; below 0: no sentences.
    static constexpr double not_in_list = 99;
    static double objection(const std::vector<Row>& rows, size_t start, const std::string& text);
    // A place in the model's first sentence where something sent before has the same sounds as what stands there: whether it
    // was put in, and the model's objection to it there.
    struct Place { size_t start; std::string text; std::vector<int32_t> readings; double here; bool dictionary, put_in; };
    // What was sent before, put into the model's sentences where the sounds are the same.  For each row: its text rewritten
    // (empty: nothing to put in), and whether that goes before the row or after it; for the first row, its places.
    struct Fused { std::string text; bool before = true; std::vector<Place> places; };
    using IsWord = std::function<bool(const std::string& text, const std::vector<int32_t>& readings)>;
    std::vector<Fused> fuse(const std::vector<Row>& rows, int64_t now, const IsWord& is_word) const;
    // The sentence the person sent, in the end, where these places were: learns from what stands there now.
    void learn(const std::string& sentence, const std::vector<Place>& places);
    void transaction(const std::function<void()>& changes);
    // A right click on a 「記憶」 candidate (windows/docs/personal-memory-manager-spec.md §8): takes out every row of this text
    // that these keys recall, and those with the same readings, which would bring it back by fusion.  `gone` gets them with
    // the places they had, for restore.  False when the file could not be written: then nothing is forgotten here either.
    using Taken = std::vector<std::pair<size_t, MemoryRecord>>;
    bool forget(const std::string& keys, const std::string& text, Taken* gone);
    // Puts them back where they were, counts and times as they were.  One remembered again meanwhile keeps both counts.
    bool restore(const Taken& rows);
private:
    struct Identity { uint32_t volume = 0; uint64_t index = 0, size = 0, mtime = 0; bool operator==(const Identity& o) const { return volume == o.volume && index == o.index && size == o.size && mtime == o.mtime; } };
    bool identity_on_disk(Identity* id) const;
    void remove_stale_temporaries();
    void read_rows_from_disk();
    void refresh_from_disk();
    bool save();                                 // false: the file is as it was
    void with_exclusive_lock(const std::function<void()>& body);
    void mutate(const std::function<void()>& change);
    bool mutate_or_undo(const std::function<bool()>& change);   // change: false when there is nothing to write
    void reindex();
    void prune(int64_t now);

    std::wstring path_, folder_, name_;
    std::vector<MemoryRecord> rows_;
    std::unordered_map<std::string, std::vector<size_t>> by_typed_, by_clean_;
    std::unordered_map<int32_t, std::vector<size_t>> by_first_reading_;
    bool unreadable_ = false, not_looked_at_ = false, in_transaction_ = false, lock_unavailable_reported_ = false;
    bool have_seen_ = false; Identity last_seen_on_disk_;
    struct Last { std::string keys, text; int64_t at; };
    std::map<std::string, Last> last_commit_;
};

}  // namespace aqw
