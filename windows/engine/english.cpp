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
// As 「降低負載」 decides it (engine.cpp check_low_impact), looked at once a second at most, when a question comes.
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
    if (!ok || !MoveFileExW(tmp.c_str(), own_path_.c_str(), MOVEFILE_REPLACE_EXISTING)) { DeleteFileW(tmp.c_str()); log("[engine] English words not saved"); }
}

std::optional<ojson> EnglishWords::handle(const nlohmann::json& j) {
    const std::string op = j.value("op", std::string());
    if (op == "complete") {
        ojson out; out["schema"] = schema; out["op"] = "word"; out["client_id"] = j.value("client_id", std::string());
        out["seq"] = j.value("seq", (uint64_t)0); out["word"] = complete(j.value("typed", std::string()), j.value("typing", false), j.value("exact", false));
        return out;
    }
    if (op == "learn" && j.contains("words") && j["words"].is_array()) {
        std::vector<std::string> words; for (const auto& w : j["words"]) if (w.is_string() && words.size() < 200) words.push_back(w.get<std::string>());
        learn(words, unix_now(), j.value("typing", false)); return std::nullopt;
    }
    log("[engine] English words: unknown op"); return std::nullopt;
}

}  // namespace aqw
