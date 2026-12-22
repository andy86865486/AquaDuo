// 英文補完 (windows/docs/punctuation-composition-spec.md §9): the word an English word being typed is completed to,
// by lookup.  The person's own words first - learned from what every app's text service commits, offered from two
// letters on once they were typed twice - then the common words (data/english_words.txt, the most used first), from
// three letters on.  No model, no words around it.
//
// The most used word that begins so is what counts: when it is only one letter away (informatio, information) nothing is
// suggested, rather than the next one (informational).
//
// The engine keeps it because every app has to share what is learned, and a packaged app (Windows 11's Notepad) sees a
// private copy of HKCU.  Learned words are in english_words.tsv in the state folder (word, times, last time; plain text).
// A word typed once is only in memory, forgotten when the engine ends; the second time writes it to the file.
// Nothing is read before the first question, which comes only when the setting is on; no thread, no timer.
//
// typing (英文模式也補, §9.2): the letters go straight into the app, and the key that takes the word has work of its own there
// (Tab the next field, Space a space).  So nothing is suggested for what is already a word - the common ones, the person's
// own, and data/english_whole.txt's names and abbreviations - nor while a full-screen program is in front; a common word
// comes from four letters on; and only what the list does not have is learned, letters alone or an address.  What is no
// word but begins one (infor, typed on past the suggestion) has to come five times, or two such would end the suggestion of
// information; names and abbreviations are in english_whole.txt, so they are none of these.  The file is
// written when there is a new word in it, not each time an old one is typed again (their counts go with it, or 20 together).
//
// The messages (aquatype-ui-english/v1) are answered on the connection's own thread, never behind a decode and without
// stopping one:
//   {"op":"complete","client_id":C,"seq":N,"typed":"iph"} -> {"op":"word","client_id":C,"seq":N,"word":"iPhone"}   ("": none)
//   {"op":"learn","client_id":C,"words":["iPhone","a@b.tw"]}   (no answer)
//   both with "typing":true for 英文模式也補; "exact":true: only a word that goes on from the letters exactly as typed (an app
//   where they cannot be replaced)
//   {"op":"mixed","client_id":C,"typed":"iphone"} -> {"op":"mixed","client_id":C,"typed":"iphone","word":"iPhone","kind":"word","length":6,"free":true}
//   中英混打 (§9.3): what letters typed in 中 are as English, exactly as typed but for the capitals (kind: see Mixed)
#pragma once
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <nlohmann/json.hpp>

namespace aqw {

class EnglishWords {
public:
    static constexpr const char* schema = "aquatype-ui-english/v1";
    static constexpr size_t own_letters = 2, common_letters = 3, typing_letters = 4, min_word = 3, max_word = 64, max_own = 5000, max_once = 1000, unsaved_most = 20;
    static constexpr int own_times = 2;                               // typed this often, a word is offered, and written to the file
    static constexpr int fragment_times = 5;                          // typing: ... but this often one that only begins a listed word (infor)

    // whole: english_whole.txt, beside the list
    EnglishWords(std::wstring list, const std::wstring& state_dir) : list_(std::move(list)), whole_path_(list_.substr(0, list_.find_last_of(L"\\/") + 1) + L"english_whole.txt"), own_path_(state_dir + L"\\english_words.tsv") {}
    bool follow_screen = false;                                       // the installed engine: a full-screen program stops the suggestions of typing
    std::optional<nlohmann::ordered_json> handle(const nlohmann::json& j);
    // What `typed` is completed to, written as it will stand ("" for none).
    std::string complete(const std::string& typed, bool typing = false, bool exact = false);
    void learn(const std::vector<std::string>& words, int64_t now, bool typing = false);
    // 中英混打: letters typed on the bopomofo keys.  Word: Space makes them English.  Offer: a word, but Chinese typed with a
    // slip spells it too often (or it is a syllable itself: up is ㄧㄣ), so it is only among the candidates.  Begins: no word
    // yet, but one goes on so (four letters on: no syllable is that long).  The numbers: spec §9.3.
    // Split: a word and then (part of) a syllable, no Space between: pythonvu,3 is Python and ㄒㄧㄝˇ; length: the word's letters.
    // free: Chinese typed right never has these letters in a row, even while a syllable is being typed.
    enum class Mixed { None, Begins, Offer, Word, Split };
    struct MixedAnswer { Mixed kind = Mixed::None; std::string word; size_t length = 0; bool free = false; };
    void set_syllables(const std::vector<std::string>& keys);         // every syllable's keys, the tone key last (the first tone: with or without its Space); before the first question
    static constexpr uint32_t short_rank = 10000;                     // a three-letter word is one of the most used, this many
    MixedAnswer mixed(const std::string& typed);
    size_t listed() { std::lock_guard<std::mutex> g(m_); load(); return at_.size(); }
private:
    struct Own { int count = 0; int64_t last = 0; };
    struct Span { uint32_t from, size; };
    void load();                                                      // both, once
    void save() const;
    static bool valid(const std::string& w);
    std::string find(const std::string& typed, bool typing, bool exact) const;
    bool is_listed(std::string_view w) const;
    bool in_whole(std::string_view w) const;                          // english_whole.txt has it
    bool is_whole(std::string_view w) const;                          // typing: a word, a name or an abbreviation as it is
    bool is_fragment(std::string_view w) const;                       // no word, name or abbreviation, but a listed word begins so
    std::string as_written(const std::string& typed, uint32_t* rank) const;   // mixed: the word these letters are, with its capitals ("" none)
    Mixed as_word(const std::string& typed, std::string* word, uint32_t* rank = nullptr) const;   // Word, Offer or None
    bool free(const std::string& letters) const;                        // no syllable's keys begin so
    std::unordered_set<std::string> syllables_, begins_syllable_;       // the first tone's without its Space; each beginning of them, tones aside
    int needed(std::string_view w) const { return is_fragment(w) ? fragment_times : own_times; }   // typing: times until it is the person's own
    bool full_screen();
    std::string_view listed_word(uint32_t rank) const { return {text_.data() + at_[rank].from, at_[rank].size}; }
    std::wstring list_, whole_path_, own_path_; std::mutex m_; bool loaded_ = false;
    std::string whole_text_; std::vector<std::string_view> whole_;     // in order
    bool full_screen_ = false; uint64_t screen_at_ = 0;
    std::string text_; std::vector<Span> at_;                         // the common words, by how much they are used
    std::vector<uint32_t> order_;                                     // their places in at_, in alphabetical order (small letters)
    std::unordered_map<std::string, Own> own_;                        // as the person wrote them, typed own_times or more: what the file has
    struct Once { int count = 0; uint64_t order = 0; };
    std::unordered_map<std::string, Once> once_; uint64_t learned_ = 0; size_t unsaved_ = 0;   // typed less often than that; the longest ago goes first
};

}  // namespace aqw
