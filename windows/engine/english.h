// 英文補完 (windows/docs/punctuation-composition-spec.md §9.1): the word an English word being typed is completed to,
// by lookup.  The person's own words first - learned from what every app's text service commits, offered from two
// letters on once they were typed twice - then the common words (data/english_words.txt, the most used first), from
// three letters on.  No model, no words around it.
//
// The engine keeps it because every app has to share what is learned, and a packaged app (Windows 11's Notepad) sees a
// private copy of HKCU.  Learned words are in english_words.tsv in the state folder (word, times, last time; plain text).
// A word typed once is only in memory, forgotten when the engine ends; the second time writes it to the file.
// Nothing is read before the first question, which comes only when the setting is on; no thread, no timer.
//
// The messages (aquatype-ui-english/v1) are answered on the connection's own thread, never behind a decode and without
// stopping one:
//   {"op":"complete","client_id":C,"seq":N,"typed":"iph"} -> {"op":"word","client_id":C,"seq":N,"word":"iPhone"}   ("": none)
//   {"op":"learn","client_id":C,"words":["iPhone","a@b.tw"]}   (no answer)
#pragma once
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>
#include <nlohmann/json.hpp>

namespace aqw {

class EnglishWords {
public:
    static constexpr const char* schema = "aquatype-ui-english/v1";
    static constexpr size_t own_letters = 2, common_letters = 3, min_word = 3, max_word = 64, max_own = 5000, max_once = 1000;
    static constexpr int own_times = 2;                               // typed this often, a word is offered, and written to the file

    EnglishWords(std::wstring list, const std::wstring& state_dir) : list_(std::move(list)), own_path_(state_dir + L"\\english_words.tsv") {}
    std::optional<nlohmann::ordered_json> handle(const nlohmann::json& j);
    // What `typed` is completed to, written as it will stand ("" for none).
    std::string complete(const std::string& typed);
    void learn(const std::vector<std::string>& words, int64_t now);
    size_t listed() { std::lock_guard<std::mutex> g(m_); load(); return at_.size(); }
private:
    struct Own { int count = 0; int64_t last = 0; };
    struct Span { uint32_t from, size; };
    void load();                                                      // both, once
    void save() const;
    static bool valid(const std::string& w);
    std::string find(const std::string& typed) const;
    std::string_view listed_word(uint32_t rank) const { return {text_.data() + at_[rank].from, at_[rank].size}; }
    std::wstring list_, own_path_; std::mutex m_; bool loaded_ = false;
    std::string text_; std::vector<Span> at_;                         // the common words, by how much they are used
    std::vector<uint32_t> order_;                                     // their places in at_, in alphabetical order (small letters)
    std::unordered_map<std::string, Own> own_;                        // as the person wrote them, typed own_times or more: what the file has
    struct Once { int count = 0; uint64_t order = 0; };
    std::unordered_map<std::string, Once> once_; uint64_t learned_ = 0;   // typed less often than that; the longest ago goes first
};

}  // namespace aqw
