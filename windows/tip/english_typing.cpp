#include "english_typing.h"
#include <algorithm>
#include <nlohmann/json.hpp>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

namespace aqtip {
using json = nlohmann::ordered_json;
namespace {
bool letter(wchar_t c) { return (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z'); }
bool digit(wchar_t c) { return c >= L'0' && c <= L'9'; }
bool in_word(wchar_t c) { return letter(c) || digit(c) || c == L'.' || c == L'-' || c == L'_' || c == L'\'' || c == L'@' || c == L'+'; }
wchar_t low(wchar_t c) { return c >= L'A' && c <= L'Z' ? (wchar_t)(c + 32) : c; }
bool begins(const std::wstring& w, const std::wstring& p, bool as_written = false) {
    return w.size() >= p.size() && std::equal(p.begin(), p.end(), w.begin(), [&](wchar_t a, wchar_t b) { return as_written ? a == b : low(a) == low(b); });
}
bool ends(const std::wstring& t, const std::wstring& w) { return t.size() >= w.size() && t.compare(t.size() - w.size(), w.size(), w) == 0; }
std::string ascii(const std::wstring& w) { std::string s; for (wchar_t c : w) s += (char)c; return s; }   // a word has nothing else
}  // namespace

std::wstring EnglishTyping::word_before(const std::wstring& before) {
    const size_t at = Composer::word_start(before);
    if (at >= before.size() || (at == 0 && before.size() >= max_before)) return {};
    if (at > 0) { const wchar_t c = before[at - 1]; if (c > 32 && c < 127 && !wcschr(L"([{<\"'*_~>,;!?", c)) return {}; }
    return before.substr(at);
}

EnglishTyping::Take EnglishTyping::takes(const Key& k, bool repeat) const {
    if (word_.empty() || !fresh_ || !shown_ || repeat || k.shift || k.ctrl || k.alt) return Take::None;
    switch (k.vk) {
        case VK_RIGHT: return Take::Word;
        case VK_TAB: return accept_ == 0 ? Take::Word : Take::None;
        // a word finished and the Space after it often come faster than anyone reads: then it is only a space
        case VK_SPACE: return accept_ == 1 && (!k.time || (int32_t)(k.time - shown_at_) >= (int32_t)seen_ms) ? Take::WordAndSpace : Take::None;
        case VK_ESCAPE: return Take::Close;
    }
    return Take::None;
}

void EnglishTyping::passed(const Key& k) {
    const char c = k.ctrl || k.alt ? 0 : Composer::key_char(k.vk) ? Composer::key_char(k.vk) : Composer::numpad_char(k.vk);
    fresh_ = false;
    if (k.vk >= 'A' && k.vk <= 'Z' && c) { expect_ = Letter; letter_ = (wchar_t)(k.vk + 32); return; }   // what shows stays until the text is read: no blink at each letter
    hide();
    if (k.vk == VK_BACK && !k.ctrl && !k.alt) { expect_ = Back; return; }
    if (k.vk == VK_RETURN || k.vk == VK_TAB) { if (whole_typed_ && !k.ctrl && !k.alt) finish(typed_); typed_.clear(); whole_typed_ = false; }   // the caret is elsewhere next
    expect_ = c ? Other : Nothing;
}

bool EnglishTyping::changed(const CaretText& t) {
    if (!t.readable) { expect_ = Nothing; typed_.clear(); before_.clear(); whole_typed_ = false; hide(); return false; }
    const wchar_t last = t.before.empty() ? 0 : t.before.back();
    if (expect_ == Letter && low(last) != letter_) return false;     // not in the document yet
    if ((expect_ == Letter || expect_ == Other) && !before_.empty() && t.before == before_) return false;
    before_ = t.before;
    const Expect e = expect_; expect_ = Nothing;
    const std::wstring was = typed_; const bool was_whole = whole_typed_; typed_ = word_before(t.before);
    if ((e == Letter || e == Other) && typed_.size() == 1) whole_typed_ = true;                     // it begins with this key
    else if ((e == Letter || e == Other) && typed_.size() == was.size() + 1 && begins(typed_, was, true)) whole_typed_ = was_whole;
    else if (e == Back) whole_typed_ = was_whole && begins(was, typed_, true);
    else if (typed_ != was) whole_typed_ = false;
    if (!t.keep) whole_typed_ = false;                               // (so no word here is ever one to learn)
    // a character that is no part of a word, right after one: that word is done
    if (e == Other && last && !in_word(last) && t.keep && was_whole && !was.empty() && ends(t.before.substr(0, t.before.size() - 1), was)) finish(was);
    if (e != Letter && e != Other) {                                 // the caret was moved, text deleted or put in: nothing until the next letter
        if (e == Back || typed_ != was || t.selected || !t.line_empty) hide();
        return false;
    }
    if (!closed_.empty() && !begins(typed_, closed_, true)) closed_.clear();
    if (typed_.size() < 2 || typed_.size() >= max_before || t.selected || !t.line_empty || !closed_.empty() || std::none_of(typed_.begin(), typed_.end(), letter)) { hide(); return false; }
    if (!word_.empty() && (word_.size() <= typed_.size() || !begins(word_, typed_))) hide();
    ask(); return true;
}

void EnglishTyping::ask() {
    const uint64_t now = GetTickCount64();
    if (asking_ && now - asked_at_ < answer_ms) { again_ = true; return; }   // one at a time: the latest goes once that is answered
    again_ = false; asked_ = typed_; asked_at_ = now; seq_++;
    asking_ = engine_.send_now(json({{"schema", "aquatype-ui-english/v1"}, {"op", "complete"}, {"client_id", client}, {"seq", seq_}, {"typed", ascii(typed_)}, {"typing", true}, {"exact", !can_replace_}}).dump() + "\n");
    if (!asking_) hide();
}

bool EnglishTyping::answer(uint64_t seq, const std::wstring& word) {
    if (seq != seq_ || !asking_) return false;
    asking_ = false;
    if (again_) { again_ = false; if (!typed_.empty() && expect_ == Nothing && closed_.empty()) { ask(); return false; } }
    if (expect_ != Nothing || typed_ != asked_ || !closed_.empty()) return false;   // for text that has changed since
    if (word.size() <= typed_.size() || !begins(word, typed_)) { const bool had = !word_.empty(); hide(); return had; }
    if (word != word_) { hide(); word_ = word; Candidate c; c.wtext = word; c.text = ascii(word); c.provenance = {"ENGLISH"}; row_.push_back(std::move(c)); }
    fresh_ = true; return true;
}

std::optional<EnglishTyping::Insert> EnglishTyping::take(Take how, const CaretText& now) {
    if (word_.empty() || !fresh_ || (how != Take::Word && how != Take::WordAndSpace)) return std::nullopt;
    if (!now.readable || now.selected || !now.line_empty || word_before(now.before) != typed_) { leave(); return std::nullopt; }
    Insert in; const std::wstring w = word_;
    if (begins(w, typed_, true)) in.text = w.substr(typed_.size());
    else if (can_replace_) { in.erase = typed_.size(); in.text = w; }
    else { hide(); return std::nullopt; }
    hide(); typed_ = w; expect_ = Nothing;
    if (how == Take::WordAndSpace) { in.text += L' '; if (whole_typed_) finish(w); typed_.clear(); whole_typed_ = false; }
    return in;
}

void EnglishTyping::close() { hide(); closed_ = typed_; }
void EnglishTyping::leave() { hide(); expect_ = Nothing; typed_.clear(); before_.clear(); closed_.clear(); whole_typed_ = again_ = false; }

// Learned: letters alone, or an address - anything with digits or marks in it may be a password - and only words typed
// here from their first letter on.  The engine leaves out what its lists have, and writes a word the second time.
void EnglishTyping::finish(const std::wstring& word) {
    std::vector<std::string> words;
    for (auto& w : Composer::english_words(word)) if (w.find('@') != std::string::npos || std::all_of(w.begin(), w.end(), [](char c) { return letter((unsigned char)c); })) words.push_back(w);
    if (!words.empty()) engine_.send_now(json({{"schema", "aquatype-ui-english/v1"}, {"op", "learn"}, {"client_id", client}, {"words", words}, {"typing", true}}).dump() + "\n");
}

PanelView EnglishTyping::panel() const {
    PanelView v; if (word_.empty()) return v;
    v.cands = &row_; v.rows = {0}; v.suggestion = true; v.key = accept_ == 0 ? L"Tab" : accept_ == 1 ? L"空白鍵" : L"→";
    return v;
}

}  // namespace aqtip
