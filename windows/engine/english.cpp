#include "english.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include "screen.h"
#include "util.h"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

namespace aqw {
using ojson = nlohmann::ordered_json;

namespace {
bool upper(char c) { return c >= 'A' && c <= 'Z'; }
bool digit(char c) { return c >= '0' && c <= '9'; }
char low(char c) { return upper(c) ? (char)(c + 32) : c; }
char cap(char c) { return c >= 'a' && c <= 'z' ? (char)(c - 32) : c; }
bool letter(char c) { return low(c) >= 'a' && low(c) <= 'z'; }
int compare(std::string_view a, std::string_view b) {                 // alphabetical, capitals or not
    for (size_t i = 0; i < a.size() && i < b.size(); i++) if (low(a[i]) != low(b[i])) return (unsigned char)low(a[i]) < (unsigned char)low(b[i]) ? -1 : 1;
    return a.size() == b.size() ? 0 : a.size() < b.size() ? -1 : 1;
}
bool begins(std::string_view w, std::string_view p) { return w.size() >= p.size() && compare(w.substr(0, p.size()), p) == 0; }
// A word with capitals of its own (iPhone, Taiwan, NASA) is written its own way however its first letters were typed: in
// 中 a letter typed with Shift is always a capital, so iPhone begins as IPH.  One without follows them: hel hello, Hel
// Hello, HEL HELLO.
std::string written(std::string_view w, std::string_view typed) {
    if (std::any_of(w.begin(), w.end(), upper)) return std::string(w);
    std::string out(typed); out += w.substr(typed.size());
    const auto letters = std::count_if(typed.begin(), typed.end(), letter);
    if (letters >= 2 && std::count_if(typed.begin(), typed.end(), upper) == letters) std::transform(out.begin(), out.end(), out.begin(), cap);
    return out;
}
// Worth a Tab: it saves two letters, or one and puts the capitals right.
bool worth(std::string_view w, std::string_view typed) {
    if (w.size() <= typed.size()) return false;
    return w.size() >= typed.size() + 2 || std::string_view(written(w, typed)).substr(0, typed.size()) != typed;
}
}  // namespace

// Printable ASCII with a letter in it: what the text service sends, and what the file may hold (tabs separate its fields).
bool EnglishWords::valid(const std::string& w) {
    return w.size() >= min_word && w.size() <= max_word && std::any_of(w.begin(), w.end(), letter)
        && std::all_of(w.begin(), w.end(), [](unsigned char c) { return c >= 0x21 && c <= 0x7E; });
}

void EnglishWords::load() {
    if (loaded_) return;
    loaded_ = true; const auto t0 = std::chrono::steady_clock::now();
    try { text_ = read_file(list_); } catch (...) { log("[engine] English words: no list (" + narrow(list_) + "); only the person's own"); }
    for (size_t at = 0; at < text_.size();) {
        size_t end = text_.find('\n', at); if (end == std::string::npos) end = text_.size();
        size_t n = end - at; if (n && text_[at + n - 1] == '\r') n--;
        if (n && n <= max_word && text_[at] != '#') at_.push_back({(uint32_t)at, (uint32_t)n});
        at = end + 1;
    }
    at_.shrink_to_fit(); order_.resize(at_.size());
    for (uint32_t i = 0; i < order_.size(); i++) order_[i] = i;
    std::sort(order_.begin(), order_.end(), [&](uint32_t a, uint32_t b) { const int c = compare(listed_word(a), listed_word(b)); return c ? c < 0 : a < b; });
    try { whole_text_ = read_file(whole_path_); } catch (...) { log("[engine] English words: no table of whole words (" + narrow(whole_path_) + ")"); }
    const std::string_view t = whole_text_;
    for (size_t at = 0; at < t.size();) { size_t end = t.find('\n', at); if (end == t.npos) end = t.size(); size_t n = end - at; if (n && t[at + n - 1] == '\r') n--; if (n && t[at] != '#') whole_.push_back(t.substr(at, n)); at = end + 1; }
    whole_.shrink_to_fit(); std::sort(whole_.begin(), whole_.end(), [](std::string_view a, std::string_view b) { return compare(a, b) < 0; });
    std::string own; try { own = read_file(own_path_); } catch (...) {}   // none yet
    for (size_t at = 0; at < own.size();) {
        size_t end = own.find('\n', at); if (end == std::string::npos) end = own.size();
        const std::string line = own.substr(at, end - at); at = end + 1;
        const size_t t1 = line.find('\t'), t2 = t1 == std::string::npos ? t1 : line.find('\t', t1 + 1);
        if (t2 == std::string::npos || !valid(line.substr(0, t1)) || own_.size() >= max_own) continue;
        const int count = std::atoi(line.c_str() + t1 + 1); if (count >= own_times) own_[line.substr(0, t1)] = {std::min(count, 1000000), std::atoll(line.c_str() + t2 + 1)};
    }
    log("[engine] English words: " + std::to_string(at_.size()) + " listed, " + std::to_string(own_.size()) + " learned, read in "
        + std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count()) + " ms");
}

bool EnglishWords::is_listed(std::string_view w) const {
    auto it = std::lower_bound(order_.begin(), order_.end(), w, [&](uint32_t r, std::string_view t) { return compare(listed_word(r), t) < 0; });
    return it != order_.end() && compare(listed_word(*it), w) == 0;
}
bool EnglishWords::in_whole(std::string_view w) const {
    auto it = std::lower_bound(whole_.begin(), whole_.end(), w, [](std::string_view a, std::string_view b) { return compare(a, b) < 0; });
    return it != whole_.end() && compare(*it, w) == 0;
}
bool EnglishWords::is_whole(std::string_view w) const {
    return in_whole(w) || is_listed(w) || std::any_of(own_.begin(), own_.end(), [&](const auto& o) { return compare(o.first, w) == 0 && o.second.count >= needed(w); });
}
bool EnglishWords::is_fragment(std::string_view w) const {
    auto it = std::lower_bound(order_.begin(), order_.end(), w, [&](uint32_t r, std::string_view t) { return compare(listed_word(r), t) < 0; });
    return it != order_.end() && begins(listed_word(*it), w) && listed_word(*it).size() > w.size() && !in_whole(w);
}
// As 「少用資源」 decides it (engine.cpp check_low_impact), looked at once a second at most, when a question comes.
bool EnglishWords::full_screen() {
    if (!follow_screen) return false;
    const uint64_t now = GetTickCount64(); if (screen_at_ && now - screen_at_ < 1000) return full_screen_; screen_at_ = now;
    return full_screen_ = aqw::full_screen().front;
}

std::string EnglishWords::find(const std::string& typed, bool typing, bool exact) const {
    if (typed.size() < own_letters || (typing && is_whole(typed))) return {};
    auto fits = [&](std::string_view w) { return begins(w, typed) && w.size() > typed.size() && (!exact || std::string_view(written(w, typed)).substr(0, typed.size()) == typed); };
    auto offer = [&](std::string_view w) { return worth(w, typed) ? written(w, typed) : std::string(); };   // the likeliest is a letter away: nothing
    const std::string* best = nullptr; Own most;
    for (const auto& [w, o] : own_)
        if (fits(w) && (typing ? o.count >= needed(w) : worth(w, typed) || !is_fragment(w)) && (!best || o.count > most.count || (o.count == most.count && (o.last > most.last || (o.last == most.last && w < *best))))) { best = &w; most = o; }
    if (best) return offer(*best);
    if (typed.size() < (typing ? typing_letters : common_letters)) return {};
    uint32_t rank = UINT32_MAX;
    auto it = std::lower_bound(order_.begin(), order_.end(), typed, [&](uint32_t r, const std::string& t) { return compare(listed_word(r), t) < 0; });
    for (; it != order_.end() && begins(listed_word(*it), typed); ++it) if (*it < rank && fits(listed_word(*it))) rank = *it;
    return rank == UINT32_MAX ? std::string() : offer(listed_word(rank));
}

// Digits right before a word (3iPh: the numeric keypad's, 「3 iPhones」 without the space) are part of it only if a word
// begins so (4WD, an address); otherwise the word after them is looked for.
std::string EnglishWords::complete(const std::string& typed, bool typing, bool exact) {
    if (typed.size() > max_word || std::none_of(typed.begin(), typed.end(), letter)) return {};
    std::lock_guard<std::mutex> g(m_); load();
    if (typing && full_screen()) return {};
    std::string w = find(typed, typing, exact); if (!w.empty() || !digit(typed[0])) return w;
    size_t n = 0; while (n < typed.size() && digit(typed[n])) n++;
    w = find(typed.substr(n), typing, exact); return w.empty() ? w : typed.substr(0, n) + w;
}

void EnglishWords::learn(const std::vector<std::string>& words, int64_t now, bool typing) {
    std::lock_guard<std::mutex> g(m_); load(); bool changed = false, added = false;
    for (const auto& w : words) if (valid(w)) {
        if (typing && (is_listed(w) || (w.find('@') == std::string::npos && !std::all_of(w.begin(), w.end(), letter)))) continue;
        if (auto it = own_.find(w); it != own_.end()) { it->second.count = std::min(it->second.count + 1, 1000000); it->second.last = now; changed = true; continue; }
        Once& o = once_[w]; o.order = ++learned_;
        if (++o.count >= (typing ? needed(w) : own_times)) { own_[w] = {o.count, now}; once_.erase(w); changed = added = true; }
        else if (once_.size() > max_once) once_.erase(std::min_element(once_.begin(), once_.end(), [](const auto& a, const auto& b) { return a.second.order < b.second.order; }));
    }
    if (!changed || (typing && !added && ++unsaved_ < unsaved_most)) return;   // not often enough yet: nothing is written
    unsaved_ = 0;
    while (own_.size() > max_own)                                     // full: the least typed goes, the longest ago first
        own_.erase(std::min_element(own_.begin(), own_.end(), [](const auto& a, const auto& b) { return a.second.count != b.second.count ? a.second.count < b.second.count : a.second.last < b.second.last; }));
    save();
}

void EnglishWords::save() const {                                     // the whole file, replaced at once
    std::string s; for (const auto& [w, o] : own_) s += w + "\t" + std::to_string(o.count) + "\t" + std::to_string(o.last) + "\n";
    const std::wstring tmp = own_path_ + L".tmp";
    FILE* f = _wfopen(tmp.c_str(), L"wb"); if (!f) { log("[engine] English words not saved"); return; }
    const bool ok = std::fwrite(s.data(), 1, s.size(), f) == s.size(); std::fclose(f);
    bool moved = false; for (int attempt = 0; ok && attempt < 20 && !(moved = MoveFileExW(tmp.c_str(), own_path_.c_str(), MOVEFILE_REPLACE_EXISTING) != 0); attempt++) Sleep(5);   // a reader holding the old file open, as in memory.cpp
    if (!moved) { DeleteFileW(tmp.c_str()); log("[engine] English words not saved"); }
}

// ---- 中英混打 (spec §9.3)
// The word, with capitals of its own only when it is never written without (iphone iPhone; may, not May); rank: its place in
// the common list, UINT32_MAX when it is only in the others.
std::string EnglishWords::as_written(const std::string& typed, uint32_t* rank) const {
    std::string_view found; bool plain = false; *rank = UINT32_MAX;
    auto see = [&](std::string_view w) { if (w == typed || std::none_of(w.begin(), w.end(), upper)) plain = true; if (found.empty()) found = w; };
    for (auto it = std::lower_bound(order_.begin(), order_.end(), typed, [&](uint32_t r, const std::string& t) { return compare(listed_word(r), t) < 0; });
         it != order_.end() && compare(listed_word(*it), typed) == 0; ++it) { see(listed_word(*it)); *rank = std::min(*rank, *it); }
    for (auto it = std::lower_bound(whole_.begin(), whole_.end(), typed, [](std::string_view a, const std::string& b) { return compare(a, b) < 0; });
         it != whole_.end() && compare(*it, typed) == 0; ++it) see(*it);
    for (const auto& [w, o] : own_) if (compare(w, typed) == 0) see(w);
    return found.empty() ? std::string() : plain ? typed : std::string(found);
}
// Two letters: no list has them, and most are what Chinese typed with a slip spells.  These hardly ever are (winbench
// two_letters.py: under 0.06 in 10,000 characters with one key in twenty wrong) ...
static const char* const kShortWords = " ok hi is it in on of or we me he be at as us if an am pm vs tv pc id ig fb qa pr hr vr ar ps js ts db os ";
// ... and these are syllables, or a slip away from common ones.
static const char* const kShortOffers = " up ai ui do dj fm cp go no so to ip ux mv yo my by ";
static bool one_of(const char* list, const std::string& w) { std::string t = " "; for (char c : w) t += low(c); return std::string_view(list).find(t + " ") != std::string_view::npos; }
// Three letters, common in Chinese text and not among the most used words of English (or in no list): as they are written.
static const char* const kAcronyms =
    " API app BBS bug CEO CPU CRM CSS CSV DIY DNA DNS exe ERP FAQ FTP GIF git GPS GPT GPU HBO HDD iOS "
    "IoT ISO JPG KOL KPI KTV LCD LED LLM log Mac MBA MVP NAS NBA NFC NGO NPC NPM OEM OCR ODM PCB PDF "
    "PHP PNG POS PPT PTT PVC RAM RGB ROM RPG SDK SEO SMS SOP SQL SSD SSH TCP UDP URL USB VIP VPN VPS "
    "WTO XML ";
// The words of two letters that may have Chinese right after them with no Space (two_letters.py's rarest: not me, we, tv ...)
static const char* const kShortSplits = " ok hi is it in on of if am an pm vs pc id ig fb qa js ts db os ps ";
static bool tone_key(char c) { return c == ' ' || c == '3' || c == '4' || c == '6' || c == '7'; }
void EnglishWords::set_syllables(const std::vector<std::string>& keys) {
    for (auto s : keys) {
        if (!s.empty() && s.back() == ' ') s.pop_back(); if (s.empty()) continue;
        syllables_.insert(s); if (tone_key(s.back())) s.pop_back();
        for (size_t n = 1; n <= s.size(); n++) begins_syllable_.insert(s.substr(0, n));
    }
}
bool EnglishWords::free(const std::string& letters) const {
    std::string l; for (char c : letters) l += low(c);
    return l.size() >= 4 || (!begins_syllable_.empty() && !begins_syllable_.count(l));
}
EnglishWords::Mixed EnglishWords::as_word(const std::string& typed, std::string* word, uint32_t* rank_out) const {
    word->clear(); if (typed.size() < 2 || typed.size() > max_word) return Mixed::None;
    if (typed.size() == 2) {
        const bool w = one_of(kShortWords, typed); if (!w && !one_of(kShortOffers, typed)) return Mixed::None;
        *word = typed; return w ? Mixed::Word : Mixed::Offer;
    }
    if (typed.size() == 3) {
        const std::string_view all = kAcronyms;
        for (size_t at = 1; at + 3 < all.size(); at += 4) if (compare(all.substr(at, 3), typed) == 0) { *word = std::any_of(typed.begin(), typed.end(), upper) ? typed : std::string(all.substr(at, 3)); return Mixed::Word; }
    }
    uint32_t rank = UINT32_MAX; *word = as_written(typed, &rank); if (rank_out) *rank_out = rank; if (word->empty()) return Mixed::None;
    if (typed.size() >= 4 || rank < short_rank) return Mixed::Word;
    const bool own = std::any_of(own_.begin(), own_.end(), [&](const auto& o) { return compare(o.first, typed) == 0; });
    return own && free(typed) ? Mixed::Word : Mixed::Offer;
}
EnglishWords::MixedAnswer EnglishWords::mixed(const std::string& typed) {
    MixedAnswer a; if (typed.size() < 2 || typed.size() > max_word + 5) return a;
    std::lock_guard<std::mutex> g(m_); load();
    size_t letters = 0; while (letters < typed.size() && letter(typed[letters])) letters++;
    if (letters == typed.size()) {
        a.kind = as_word(typed, &a.word); a.length = letters; a.free = free(typed);
        if (a.kind != Mixed::None) return a;
        if (typed.size() >= 4) {
            auto it = std::lower_bound(order_.begin(), order_.end(), typed, [&](uint32_t r, const std::string& t) { return compare(listed_word(r), t) < 0; });
            if ((it != order_.end() && begins(listed_word(*it), typed)) || std::any_of(own_.begin(), own_.end(), [&](const auto& o) { return begins(o.first, typed); })) { a.kind = Mixed::Begins; return a; }
        }
    }
    // A word and a syllable after it, the most used word when it can be cut in two ways (office and ru8, not officer and u8) - all of one when the tone is there, else the beginning of one
    std::string t = typed; const bool toned = tone_key(t.back()); if (t.back() == ' ') t.pop_back();
    if (toned && syllables_.count(t)) return a;
    uint32_t best = 0;
    for (size_t n = std::min(letters, t.size() - 1); n >= 2; n--) {
        if (t.size() - n > 4) break;                                     // (no syllable is longer, its tone with it)
        const std::string w = t.substr(0, n), rest = t.substr(n); std::string word;
        if (!(toned ? syllables_.count(rest) : begins_syllable_.count(rest)) || (n == 2 && !one_of(kShortSplits, w)) || !free(w)) continue;
        uint32_t rank = UINT32_MAX;
        if (as_word(w, &word, &rank) == Mixed::Word && (a.kind != Mixed::Split || rank < best)) { a.kind = Mixed::Split; a.word = word; a.length = n; a.free = true; best = rank; }
    }
    return a;
}

std::optional<ojson> EnglishWords::handle(const nlohmann::json& j) {
    const std::string op = j.value("op", std::string());
    if (op == "complete") {
        ojson out; out["schema"] = schema; out["op"] = "word"; out["client_id"] = j.value("client_id", std::string());
        out["seq"] = j.value("seq", (uint64_t)0); out["word"] = complete(j.value("typed", std::string()), j.value("typing", false), j.value("exact", false));
        return out;
    }
    if (op == "mixed") {
        const std::string typed = j.value("typed", std::string()); const MixedAnswer a = mixed(typed);
        ojson out; out["schema"] = schema; out["op"] = "mixed"; out["client_id"] = j.value("client_id", std::string()); out["typed"] = typed; out["word"] = a.word;
        out["kind"] = a.kind == Mixed::Word ? "word" : a.kind == Mixed::Offer ? "offer" : a.kind == Mixed::Begins ? "begins" : a.kind == Mixed::Split ? "split" : "";
        out["length"] = a.length; out["free"] = a.free;
        return out;
    }
    if (op == "learn" && j.contains("words") && j["words"].is_array()) {
        std::vector<std::string> words; for (const auto& w : j["words"]) if (w.is_string() && words.size() < 200) words.push_back(w.get<std::string>());
        learn(words, unix_now(), j.value("typing", false)); return std::nullopt;
    }
    log("[engine] English words: unknown op"); return std::nullopt;
}

}  // namespace aqw
