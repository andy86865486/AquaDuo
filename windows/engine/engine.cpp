// AquaDuoEngine for Windows: the same program as Sources/AquaTypeEngine/main.swift - the input method starts it as a
// child process and talks to it in JSON lines over stdin/stdout - in C++, on the decoder's C API (aquadecoder.dll, the
// CPU backend).  Every rule below is the Swift engine's; the comments there carry the reasons.
//   AquaDuoEngine --command serve-ui-jsonl --fallback-aqds F --fallback-manifest M
//                  [--decoder-dir D] [--metallib L] [--char-to-keys C] [--char-readings R] [--char-readings-tw T] [--english-words E] [--state-dir S]
//                  (R: a character's other readings, terra_pinyin.dict.yaml; T: Taiwan's, char_readings_tw.tsv, which
//                  replace R's for the characters it has; E: the common English words, english_words.txt; by default the ones beside C, if there)
//   AquaDuoEngine --command measure --decoder-dir D     (this machine's speed for 運算方式「自動」: HKCU\Software\AquaDuo\ComputeMeasure)
//   AquaDuoEngine --command measure-status              (what that measurement says, and whether the hardware changed since)
//   AquaDuoEngine --command english-check --sentences S --english-words E   (英文補完: how often it is right, keystrokes saved, lookup time)
//   AquaDuoEngine --command english-check --text T --english-words E        (英文模式也補, over English text)
//   AquaDuoEngine --check-char-coverage C
//   AquaDuoEngine --selftest [--raw K] --decoder-dir D ...
//   AquaDuoEngine --version
#include <algorithm>
#include <chrono>
#include <cmath>
#include <climits>
#include <cstdio>
#include <deque>
#include <fcntl.h>
#include <io.h>
#include <iostream>
#include <map>
#include <memory>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>
#include <optional>
#include <atomic>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>
#include <nlohmann/json.hpp>
#include "aquadecoder.h"
#include "aqds.h"
#include "compute.h"
#include "english.h"
#include "identity.h"
#include "memory.h"
#include "screen.h"
#include "settings.h"
#include "util.h"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <sddl.h>
#include <shlobj.h>

using namespace aqw;
using json = nlohmann::json;
using ojson = nlohmann::ordered_json;

// ---------------------------------------------------------------- the contract (Sources/AquaTypeUIContract/UIFallback.swift)
namespace contract {
const char* request_schema = "aquatype-ui-fallback-request/v1";
const char* response_schema = "aquatype-ui-fallback-response/v1";
const char* commit_schema = "aquatype-ui-personal-commit/v1";
const char* ack_schema = "aquatype-ui-personal-commit-ack/v1";
const char* failure_schema = "aquatype-ui-failure/v1";
const char* visible_path = "DETERMINISTIC_RIME_AQDS_PERSONAL_V1";
const char* decoder_visible_path = "DECODER_V1";
const char* src_aqds = "G_NATIVE_AQDS"; const char* src_memory = "G_DECODER_MEMORY"; const char* src_model = "G_DECODER_MODEL"; const char* src_chars = "G_CHAR_TABLE";

bool is_han(char32_t v) {
    return (v >= 0x3400 && v <= 0x4DBF) || (v >= 0x4E00 && v <= 0x9FFF) || (v >= 0xF900 && v <= 0xFAFF) || (v >= 0x20000 && v <= 0x2A6DF)
        || (v >= 0x2A700 && v <= 0x2EBEF) || (v >= 0x2F800 && v <= 0x2FA1F) || (v >= 0x30000 && v <= 0x323AF);
}
bool is_cjk(const std::string& t) { if (t.empty()) return false; for (char32_t c : code_points(t)) if (!is_han(c)) return false; return true; }
std::string identity(const std::string& raw) { return base64(raw); }
std::string context_identity(const std::string& ctx) { return sha256_hex(ctx); }
bool printable_id(const std::string& s) { if (s.empty() || s.size() > 128) return false; for (unsigned char c : s) if (c < 0x21 || c > 0x7E) return false; return true; }
bool printable_keys(const std::string& s) { if (s.empty() || s.size() > 256) return false; for (unsigned char c : s) if (c < 0x20 || c > 0x7E) return false; return true; }
struct invalid : std::runtime_error { using std::runtime_error::runtime_error; };

struct Request {
    std::string client_id, raw_keys, raw_identity, committed, context_identity; uint64_t generation = 0; int max_candidates = 9;
    static Request parse(const json& j) {
        Request r; if (j.at("schema").get<std::string>() != request_schema) throw invalid("invalid UI fallback request envelope");
        r.client_id = j.at("client_id").get<std::string>(); r.generation = j.at("client_generation").get<uint64_t>(); r.raw_keys = j.at("raw_keys").get<std::string>();
        r.raw_identity = j.at("raw_identity").get<std::string>(); r.max_candidates = j.at("max_candidates").get<int>();
        if (j.contains("committed_context_utf8")) { r.committed = j.at("committed_context_utf8").get<std::string>(); r.context_identity = j.at("context_identity").get<std::string>(); }
        else { if (j.contains("context_identity")) throw invalid("context identity requires an explicit context field"); r.context_identity = contract::context_identity(""); }
        return r;
    }
    void validate() const {
        if (!printable_id(client_id) || generation == 0 || !printable_keys(raw_keys) || raw_identity != identity(raw_keys)
            || committed.size() > 768 || utf16_units(committed) > 256 || context_identity != contract::context_identity(committed) || max_candidates < 1 || max_candidates > 64)
            throw invalid("invalid UI fallback request envelope");
    }
};
struct Commit {
    std::string client_id, event_id, raw_keys, raw_identity, text; uint64_t generation = 0; int64_t timestamp = 0; int count_delta = 1;
    static Commit parse(const json& j) {
        Commit c; if (j.at("schema").get<std::string>() != commit_schema) throw invalid("invalid UI personal commit envelope");
        c.client_id = j.at("client_id").get<std::string>(); c.event_id = j.at("event_id").get<std::string>(); c.generation = j.at("client_generation").get<uint64_t>();
        c.raw_keys = j.at("raw_keys").get<std::string>(); c.raw_identity = j.at("raw_identity").get<std::string>(); c.text = j.at("selected_text").get<std::string>();
        c.timestamp = j.at("timestamp_unix_seconds").get<int64_t>(); c.count_delta = j.at("count_delta").get<int>(); return c;
    }
    void validate() const {
        bool text_ok = !text.empty() && text.size() <= 256, han = false;
        for (char32_t cp : code_points(text)) { if (cp < 0x20 || (cp >= 0x7F && cp < 0xA0)) text_ok = false; han |= is_han(cp); }   // CharacterSet.controlCharacters: Cc
        if (!printable_id(client_id) || !printable_id(event_id) || generation == 0 || !printable_keys(raw_keys) || raw_identity != identity(raw_keys)
            || !text_ok || !han || timestamp < 0 || timestamp > 4102444800LL || count_delta != 1)
            throw invalid("invalid UI personal commit envelope");
    }
};
// 「忘記」 and 「復原」 (windows/docs/personal-memory-manager-spec.md §8): a right click on a 「記憶」 candidate, and another on the
// same row.  restore names the forget it undoes by its event_id.  Answered with "done": whether it is so in the file now.
const char* forget_schema = "aquatype-ui-personal-forget/v1";
struct Forget {
    std::string op, client_id, event_id, raw_keys, raw_identity, text;
    static Forget parse(const json& j) {
        Forget f; f.op = j.at("op").get<std::string>(); f.client_id = j.at("client_id").get<std::string>(); f.event_id = j.at("event_id").get<std::string>();
        if (f.op == "forget") { f.raw_keys = j.at("raw_keys").get<std::string>(); f.raw_identity = j.at("raw_identity").get<std::string>(); f.text = j.at("selected_text").get<std::string>(); }
        return f;
    }
    void validate() const {
        const bool forget = op == "forget" && printable_keys(raw_keys) && raw_identity == identity(raw_keys) && !text.empty() && text.size() <= 256;
        if (!printable_id(client_id) || !printable_id(event_id) || !(forget || op == "restore")) throw invalid("invalid UI personal forget envelope");
    }
};
struct Candidate { std::string text; std::vector<std::string> provenance; std::optional<int> consumed; };
}  // namespace contract

// ---------------------------------------------------------------- the tables
namespace pinyin {
// A Hanyu Pinyin syllable with its tone number, as Terra Pinyin writes it ("zhuang4", "lve4", "eh1", "r5"), turned into
// the keys that type it on the standard bopomofo layout, in char_to_keys.json's form (no key for the first tone): the
// standard spelling rules, which Rime's pinyin_to_zhuyin (the Mac's schema converts with it) applies.  nullopt: no syllable.
std::optional<std::string> keys(const std::string& py) {
    static const std::map<std::string, std::string> initials = {
        {"b", "1"}, {"p", "q"}, {"m", "a"}, {"f", "z"}, {"d", "2"}, {"t", "w"}, {"n", "s"}, {"l", "x"}, {"g", "e"}, {"k", "d"}, {"h", "c"},
        {"j", "r"}, {"q", "f"}, {"x", "v"}, {"zh", "5"}, {"ch", "t"}, {"sh", "g"}, {"r", "b"}, {"z", "y"}, {"c", "h"}, {"s", "n"}};
    static const std::map<std::string, std::string> finals = {
        {"", ""}, {"a", "8"}, {"o", "i"}, {"e", "k"}, {"eh", ","}, {"ai", "9"}, {"ei", "o"}, {"ao", "l"}, {"ou", "."}, {"an", "0"}, {"en", "p"},
        {"ang", ";"}, {"eng", "/"}, {"er", "-"},
        {"i", "u"}, {"ia", "u8"}, {"io", "ui"}, {"ie", "u,"}, {"iai", "u9"}, {"iao", "ul"}, {"iu", "u."}, {"iou", "u."}, {"ian", "u0"}, {"in", "up"},
        {"iang", "u;"}, {"ing", "u/"},
        {"u", "j"}, {"ua", "j8"}, {"uo", "ji"}, {"uai", "j9"}, {"ui", "jo"}, {"uei", "jo"}, {"uan", "j0"}, {"un", "jp"}, {"uen", "jp"}, {"uang", "j;"},
        {"ong", "j/"}, {"ueng", "j/"},
        {"v", "m"}, {"ve", "m,"}, {"van", "m0"}, {"vn", "mp"}, {"iong", "m/"}};
    static const char* const tones[] = {"", "6", "3", "4", "7"};          // ˉ ˊ ˇ ˋ ˙
    if (py.size() < 2 || py.back() < '1' || py.back() > '5') return std::nullopt;
    std::string s = py.substr(0, py.size() - 1), ini, fin;
    for (char c : s) if (c < 'a' || c > 'z') return std::nullopt;
    if (s == "r") s = "er";                                               // the 兒 of 兒化 (r5)
    auto starts = [](const std::string& t, const char* p) { return t.rfind(p, 0) == 0; };
    if (s[0] == 'y') { const std::string r = s.substr(1);                 // no initial: y and w write ㄧ ㄩ and ㄨ
        fin = starts(r, "u") ? "v" + r.substr(1) : r == "ong" ? "iong" : starts(r, "i") ? r : "i" + r; }
    else if (s[0] == 'w') { const std::string r = s.substr(1); fin = starts(r, "u") ? r : "u" + r; }
    else {
        for (const char* i : {"zh", "ch", "sh"}) if (starts(s, i)) { ini = i; break; }
        if (ini.empty() && initials.count(s.substr(0, 1))) ini = s.substr(0, 1);
        fin = s.substr(ini.size());
        if ((ini == "j" || ini == "q" || ini == "x") && starts(fin, "u")) fin = "v" + fin.substr(1);   // ju 居 is ㄐㄩ
        if (fin == "i" && (ini == "zh" || ini == "ch" || ini == "sh" || ini == "r" || ini == "z" || ini == "c" || ini == "s")) fin.clear();   // 知 吃 詩 日 資 雌 思
    }
    if (fin == "ue") fin = "ve";                                          // lue 略 (Terra Pinyin writes lve)
    if (ini.empty() && fin.empty()) return std::nullopt;
    const auto f = finals.find(fin); if (f == finals.end()) return std::nullopt;
    return (ini.empty() ? std::string() : initials.at(ini)) + f->second + tones[py.back() - '1'];
}
}  // namespace pinyin

namespace bopomofo {
// A syllable written in bopomofo as the keys that type it (ㄧㄝˋ: u,4; first tone has no mark and no key); null when it is not one.
std::optional<std::string> keys(const std::string& written) {
    static const std::string marks = "ㄅㄆㄇㄈㄉㄊㄋㄌㄍㄎㄏㄐㄑㄒㄓㄔㄕㄖㄗㄘㄙㄧㄨㄩㄚㄛㄜㄝㄞㄟㄠㄡㄢㄣㄤㄥㄦˊˇˋ˙", typed = "1qaz2wsxedcrfv5tgbyhnujm8ik,9ol.0p;/-6347";
    static const std::vector<char32_t> table = code_points(marks); std::string out;
    for (char32_t c : code_points(written)) { const auto it = std::find(table.begin(), table.end(), c); if (it == table.end()) return std::nullopt; out += typed[(size_t)(it - table.begin())]; }
    if (out.empty()) return std::nullopt; return out;
}
}  // namespace bopomofo

struct CharKeyIndex {
    size_t count = 0; std::unordered_map<std::string, std::vector<std::string>> by_raw;
    explicit CharKeyIndex(const std::wstring& path) {
        const json d = json::parse(read_file(path)); if (!d.is_object()) throw std::runtime_error("char_to_keys.json must be {char: keys}");
        for (auto it = d.begin(); it != d.end(); ++it) by_raw[it.value().get<std::string>()].push_back(it.key());   // nlohmann's object is sorted by key, as the Swift side sorts
        count = d.size();
    }
    // char_to_keys.json gives each character one reading; 行 typed ㄏㄤˊ or 蔚 typed ㄩˋ has no character there.  The
    // other readings come from a Rime dictionary ("char<TAB>pinyin<TAB>share%", terra_pinyin): a reading with at least
    // `min_share` percent (below that they are mostly tone sandhi, 一 yi2 1%) is added under its keys.  Pinyin is turned
    // into keys by the spelling rules (pinyin::keys).  A reading used less than the table's own sorts after the
    // characters of its frequency tier (ranked / known / other) that read it as their table reading.
    // What the table itself types for the characters that have one reading only checks the rules: a syllable for which
    // other keys win, by three characters or more, is listed in `disagreements` (the engine logs it).  Those keys were
    // once the conversion itself; a syllable no such character has was lost (欸 ei1 eh1, 切 qie1, 聽 ting4), and one or two
    // characters the table reads the Taiwan way decided a whole syllable (啊 a1 as ㄧㄚ, 台 tai1 as ㄉㄞ).
    // Terra Pinyin reads as the Mainland does (期 qi1, 微 wei1, 蒙 meng3).  A character in Taiwan's list (`taiwan`,
    // data/char_readings_tw.tsv: McBopomofo's readings and the Ministry's, packaging/build_char_readings.py) has those as
    // its readings instead, all of them.  Terra Pinyin still says how much each is used: its share for the same keys, else
    // for the same syllable in another tone; one it has no share for sorts after (as used least).
    std::set<std::string> minor;      // raw + '\t' + char
    size_t added = 0, taiwan_added = 0, taiwan_chars = 0, demoted = 0; std::vector<std::string> disagreements;
    std::map<std::string, std::vector<std::string>> taiwan;   // char -> keys
    void read_taiwan(const std::wstring& path) {
        const std::string text = read_file(path); size_t at = 0;
        while (at < text.size()) {
            size_t end = text.find('\n', at); if (end == std::string::npos) end = text.size();
            std::string line = text.substr(at, end - at); at = end + 1; if (!line.empty() && line.back() == '\r') line.pop_back();
            const size_t tab = line.find('\t'); if (line.empty() || line[0] == '#' || tab == std::string::npos) continue;
            std::vector<std::string> keys; size_t k = tab + 1;
            while (k < line.size()) { size_t sp = line.find(' ', k); if (sp == std::string::npos) sp = line.size(); if (sp > k) keys.push_back(line.substr(k, sp - k)); k = sp + 1; }
            if (code_points(line.substr(0, tab)).size() == 1 && !keys.empty()) taiwan[line.substr(0, tab)] = keys;
        }
    }
    static std::string toneless(const std::string& k) { return !k.empty() && std::string("3467").find(k.back()) != std::string::npos ? k.substr(0, k.size() - 1) : k; }
    // terra: Terra Pinyin's dictionary ("" for none); `taiwan` read first
    void add_readings(const std::wstring& terra, double min_share = 5.0) {
        std::map<std::string, std::vector<std::pair<std::string, double>>> readings; std::map<std::string, std::string> table;
        for (auto& [raw, chs] : by_raw) for (auto& ch : chs) table[ch] = raw;
        const std::string text = terra.empty() ? std::string() : read_file(terra); bool body = false; size_t at = 0;
        while (at < text.size()) {
            size_t end = text.find('\n', at); if (end == std::string::npos) end = text.size();
            std::string line = text.substr(at, end - at); at = end + 1; if (!line.empty() && line.back() == '\r') line.pop_back();
            if (!body) { body = line.rfind("...", 0) == 0; continue; }
            if (line.empty() || line[0] == '#') continue;
            const size_t t1 = line.find('\t'); if (t1 == std::string::npos) continue;
            const size_t t2 = line.find('\t', t1 + 1);
            const std::string ch = line.substr(0, t1), py = line.substr(t1 + 1, t2 == std::string::npos ? std::string::npos : t2 - t1 - 1);
            if (code_points(ch).size() != 1 || !table.count(ch)) continue;
            double share = -1; if (t2 != std::string::npos && line.back() == '%') share = std::atof(line.c_str() + t2 + 1);
            readings[ch].push_back({py, share});
        }
        std::map<std::string, std::map<std::string, int>> votes;
        for (auto& [ch, rs] : readings) if (rs.size() == 1) votes[rs[0].first][table[ch]]++;
        for (auto& [py, v] : votes) { const auto k = pinyin::keys(py); const int agree = k && v.count(*k) ? v.at(*k) : 0;
            for (auto& [keys, n] : v) if (n >= 3 && n > agree) { disagreements.push_back(py); break; } }
        std::set<std::string> chars; for (auto& [ch, rs] : readings) chars.insert(ch);
        for (auto& [ch, ks] : taiwan) if (table.count(ch)) chars.insert(ch);
        static const std::vector<std::pair<std::string, double>> none;
        for (auto& ch : chars) {
            const auto r = readings.find(ch); const auto& rs = r == readings.end() ? none : r->second;
            if (const auto tw = taiwan.find(ch); tw != taiwan.end()) {
                std::vector<std::pair<std::string, double>> terra_keys;
                for (auto& [py, share] : rs) if (const auto k = pinyin::keys(py)) terra_keys.push_back({*k, share < 0 ? 100 : share});
                auto share_of = [&](const std::string& k) { double exact = -1, same = -1;
                    for (auto& [t, s] : terra_keys) { if (t == k) exact = std::max(exact, s); else if (toneless(t) == toneless(k)) same = std::max(same, s); }
                    return exact >= 0 ? exact : same >= 0 ? same : 0.0; };
                const std::string& own = table[ch]; const double own_share = share_of(own); std::map<std::string, double> by_keys;
                for (auto& k : tw->second) if (k != own) by_keys[k] = share_of(k);
                for (auto& [keys, s] : by_keys) { by_raw[keys].push_back(ch); added++; taiwan_added++; if (s < own_share) minor.insert(keys + "\t" + ch); }
                // The table's own reading, when Taiwan does not read the character so (期 ㄑㄧ, 微 ㄨㄟ, 息 ㄒㄧ): still typed, as
                // some are said (垃圾 ㄌㄚ ㄐㄧ), but after the characters that read it so (七 妻 before 期).  The table is the Mac's too.
                if (std::find(tw->second.begin(), tw->second.end(), own) == tw->second.end()) { minor.insert(own + "\t" + ch); demoted_.insert(own + "\t" + ch); demoted++; }
                taiwan_chars++; continue;
            }
            if (rs.size() < 2) continue;
            const std::string& own = table[ch]; double own_share = 0; std::map<std::string, double> by_keys;
            for (auto& [py, share] : rs) { const auto k = pinyin::keys(py); if (!k) continue; const double s = share < 0 ? 100 : share;
                if (*k == own) own_share = std::max(own_share, s); else by_keys[*k] = std::max(by_keys[*k], s); }
            for (auto& [keys, s] : by_keys) { if (s < min_share) continue;
                by_raw[keys].push_back(ch); added++; if (s < own_share) minor.insert(keys + "\t" + ch); }
        }
    }
    bool is_minor(const std::string& raw, const std::string& ch) const { return minor.count(raw + "\t" + ch) != 0; }
    // the table's reading of a character Taiwan reads otherwise (期 ㄑㄧ): the engine does not take it from the model either
    std::set<std::string> demoted_;   // raw + '\t' + char
    bool is_demoted(const std::string& raw, const std::string& ch) const { return demoted_.count(raw + "\t" + ch) != 0; }
    // 語助詞 and interjections (data/particles_tw.tsv: "char<TAB>句尾 or 單獨<TAB>readings", in bopomofo).  How common a
    // character is comes from written text, where these hardly are: 嗯 4,657th, 誒 5,218th.  They count as common, and
    // are typed by the readings they are said with as well (欸 ㄟˇ, 耶 ㄧㄝˋ): `spoken`, after the characters that read so.
    struct Particle { std::string text; bool final = false; };      // final: comes after a word, 對欸
    std::map<std::string, std::vector<Particle>> particles;          // keys -> the ones said so, in the file's order
    std::map<std::string, int> particle_chars;                       // ... and each one's place in the file
    std::set<std::string> spoken;                                    // raw + '\t' + char
    void read_particles(const std::wstring& path) {
        const std::string text = read_file(path); std::set<std::string> table; for (auto& [raw, chs] : by_raw) table.insert(chs.begin(), chs.end());
        for (size_t at = 0; at < text.size();) {
            size_t end = text.find('\n', at); if (end == std::string::npos) end = text.size();
            std::string line = text.substr(at, end - at); at = end + 1; if (!line.empty() && line.back() == '\r') line.pop_back();
            const size_t t1 = line.find('\t'), t2 = t1 == std::string::npos ? t1 : line.find('\t', t1 + 1); if (line.empty() || line[0] == '#' || t2 == std::string::npos) continue;
            const std::string ch = line.substr(0, t1); if (!table.count(ch)) continue;
            particle_chars.emplace(ch, (int)particle_chars.size());
            for (size_t k = t2 + 1; k < line.size();) { size_t sp = line.find(' ', k); if (sp == std::string::npos) sp = line.size();
                if (const auto keys = bopomofo::keys(line.substr(k, sp - k))) {
                    particles[*keys].push_back({ch, line.compare(t1 + 1, t2 - t1 - 1, "句尾") == 0});
                    auto& there = by_raw[*keys]; if (std::find(there.begin(), there.end(), ch) == there.end()) { there.push_back(ch); spoken.insert(*keys + "\t" + ch); } }
                k = sp + 1; }
        }
    }
    const std::vector<std::string>& chars(const std::string& raw) const { static const std::vector<std::string> none; auto it = by_raw.find(raw); return it == by_raw.end() ? none : it->second; }
    std::vector<std::string> coverage_gaps() const {
        static const std::string keyboard = "1234567890-qwertyuiop asdfghjkl;zxcvbnm,./"; std::vector<std::string> missing;
        for (auto& [raw, chs] : by_raw) { bool typable = !raw.empty() && raw.find_first_not_of(keyboard) == std::string::npos;
            for (auto& ch : chs) if (!typable || code_points(ch).size() != 1) missing.push_back(ch); }
        std::sort(missing.begin(), missing.end()); return missing;
    }
};

struct CharFrequency {
    std::unordered_map<std::string, int> rank; std::set<std::string> known; bool ok = false;
    explicit CharFrequency(const std::wstring& dir) {
        try {
            const json t = json::parse(read_file(dir + L"\\tables.json")); std::vector<std::string> chars = t.at("chars").get<std::vector<std::string>>(); if (chars.empty()) return;
            known.insert(chars.begin(), chars.end());
            const std::string r = read_file(dir + L"\\norm_rank.bin"); if (r.size() < 4) return;
            int32_t n; std::memcpy(&n, r.data(), 4); if (n <= 0 || r.size() < 4 + (size_t)n * 4) return;
            for (int32_t i = 0; i < n; i++) { int32_t id; std::memcpy(&id, r.data() + 4 + (size_t)i * 4, 4); if (id >= 0 && id < (int)chars.size() && !rank.count(chars[id])) rank[chars[id]] = i; }
            ok = true;
        } catch (...) {}
    }
    std::pair<int, int> order(const std::string& ch) const { auto it = rank.find(ch); if (it != rank.end()) return {0, it->second}; return {known.count(ch) ? 1 : 2, INT_MAX}; }
};

namespace bopomofo {
const std::string tone_keys = "3467";              // sorted, as the Swift side iterates them
bool is_tone(char c) { return tone_keys.find(c) != std::string::npos; }
bool ends_syllable(char c) { return c == ' ' || is_tone(c); }
const std::map<char, std::vector<char>>& neighbours() {
    static const std::map<char, std::vector<char>> m = [] {
        const std::vector<std::string> rows = {"1234567890-", "qwertyuiop", "asdfghjkl;", "zxcvbnm,./"}; std::map<char, std::set<char>> s;
        for (int ri = 0; ri < (int)rows.size(); ri++) for (int ci = 0; ci < (int)rows[ri].size(); ci++) { auto& n = s[rows[ri][ci]];
            if (ci > 0) n.insert(rows[ri][ci - 1]); if (ci + 1 < (int)rows[ri].size()) n.insert(rows[ri][ci + 1]);
            for (int dr : {-1, 1}) { int r2 = ri + dr; if (r2 < 0 || r2 >= (int)rows.size()) continue; for (int dc : {0, -1}) { int c2 = ci + dc; if (c2 >= 0 && c2 < (int)rows[r2].size()) n.insert(rows[r2][c2]); } } }
        std::map<char, std::vector<char>> out; for (auto& [k, v] : s) out[k] = std::vector<char>(v.begin(), v.end()); return out; }();
    return m;
}
}  // namespace bopomofo

// ---------------------------------------------------------------- the decoder session
// The build of the decoder aquadecoder.dll loaded (aq_dispatch.cpp), what aq_version() ends in: avx2, avx or sse.  Only
// avx2 has AVX2 for 運算方式's rule 5 (windows/docs/compute-device-spec.md §4.3): the AVX build is for CPUs such as Ivy
// Bridge, which want the GPU as much as the SSE build's do.
static std::string decoder_isa() { const std::string v = aq_version(); const size_t s = v.rfind('/'); return s == std::string::npos ? std::string() : v.substr(s + 1); }
static bool g_decode_aborted = false;   // the last aq_decode was stopped by aq_abort (only the dispatcher's worker decodes)
class DecoderSession {
public:
    aq_decoder* handle = nullptr; std::vector<std::string> syllable_keys;
    static std::unique_ptr<DecoderSession> open(const std::string& dir, const char* metallib) {
        aq_decoder* d = aq_open(dir.c_str(), metallib); if (!d) { log(std::string("[engine] decoder unavailable: ") + aq_last_error()); return nullptr; }
        log(std::string("[engine] decoder ") + aq_version());
        auto s = std::make_unique<DecoderSession>(); s->handle = d;
        try { s->syllable_keys = json::parse(read_file(widen(dir) + L"\\tables.json")).at("syllables").get<std::vector<std::string>>(); }
        catch (...) { log("[engine] tables.json has no syllables; the third source cannot follow the model's reading"); }
        return s;
    }
    std::optional<std::string> keys_of_reading(int id) const { if (id < 0 || id >= (int)syllable_keys.size()) return std::nullopt; std::string k; for (char c : syllable_keys[id]) if (c != ' ') k += c; return k; }
    std::optional<json> compose(const std::string& raw, const std::string& ctx) {
        char* out = aq_decode(handle, raw.c_str(), ctx.empty() ? nullptr : ctx.c_str());
        if (!out) { log(std::string("[engine] aq_decode failed: ") + aq_last_error()); return std::nullopt; }
        std::string s(out); aq_free(out);
        try { json p = json::parse(s);
              if (p.value("aborted", false)) { g_decode_aborted = true; return std::nullopt; }   // newer keys came: nobody wants this answer
              if (p.contains("candidates") && p["candidates"].is_array()) return p["candidates"]; } catch (...) {}
        log("[engine] compose JSON unexpected: " + std::to_string(s.size()) + " bytes"); return std::nullopt;
    }
    int candidate_budget() const { return 63; }
    std::vector<int32_t> readings(const std::string& keys) {
        if (keys.empty()) return {}; char* out = aq_readings(handle, keys.c_str()); if (!out) return {};
        std::string s(out); aq_free(out); try { return json::parse(s).get<std::vector<int32_t>>(); } catch (...) { return {}; }
    }
    // The decoder picks its tier (fast / accurate) from how long keys take, between sentences.  The tier it ends on is kept
    // in the state folder, so the next start begins on what this machine needed instead of measuring it again.
    std::wstring tier_path; int saved_tier = -1;
    void restore_tier(const std::wstring& path) {
        tier_path = path;
        try { const std::string s = read_file(path); if (s.rfind("fast", 0) == 0) saved_tier = 1; else if (s.rfind("accurate", 0) == 0) saved_tier = 0; } catch (...) {}
        if (saved_tier >= 0) aq_set_tier(handle, saved_tier);
    }
    void keep_tier() {
        const int t = aq_tier(handle); if (t == saved_tier || tier_path.empty()) return;
        if (FILE* f = _wfopen(tier_path.c_str(), L"wb")) { std::fputs(t ? "fast\n" : "accurate\n", f); std::fclose(f); saved_tier = t; log(std::string("[engine] tier ") + (t ? "fast" : "accurate")); }
    }
    void end_sentence() { aq_reset(handle); keep_tier(); }
    int32_t char_id(const std::string& ch) { return aq_char_id(handle, ch.c_str()); }

    static std::string previous_sentence(const std::string& committed) {
        static const std::set<char32_t> enders = {U'。', U'！', U'？', U'!', U'?', U'；', U';', U'…', U'\n', U'\r'};
        static const std::set<char32_t> edge = {U' ', U'\t', U'\r', U'　', U'「', U'」', U'『', U'』', U'（', U'）', U'(', U')', U'《', U'》', U'〈', U'〉', U'【', U'】', U',', U'，', U'、', U':', U'：', U'“', U'”', U'"', U'\''};
        std::vector<std::vector<char32_t>> pieces; std::vector<char32_t> cur;
        for (char32_t c : code_points(committed)) { if (enders.count(c)) { if (!cur.empty()) { pieces.push_back(cur); cur.clear(); } } else cur.push_back(c); }
        if (pieces.empty()) return "";
        auto& last = pieces.back(); size_t a = 0, b = last.size();
        while (a < b && edge.count(last[a])) a++; while (b > a && edge.count(last[b - 1])) b--;
        return utf8(last, a, b);
    }
    std::vector<std::string> prev_sentence_tokens(const std::string& committed, const std::string& client) {
        std::string prev = previous_sentence(committed);
        if (prev.empty()) { auto t = last_commit_text.find(client); auto at = last_commit_at.find(client);
            if (t != last_commit_text.end() && !t->second.empty() && (double)unix_now() - (at == last_commit_at.end() ? 0.0 : at->second) <= commit_context_lifetime) prev = t->second; }
        std::vector<char32_t> cps = code_points(prev); size_t from = cps.size() > 64 ? cps.size() - 64 : 0; std::vector<std::string> out;
        for (size_t i = from; i < cps.size(); i++) out.push_back("{\"kind\":0,\"chars\":[" + std::to_string(char_id(utf8(cps[i]))) + "],\"weights\":[1.0]}");
        return out;
    }
    std::map<std::string, json> last_rows_by_client; std::map<std::string, std::string> last_commit_text; std::map<std::string, double> last_commit_at;
    std::deque<std::string> clients_by_recency;
    static constexpr int clients_kept = 16, rows_kept = 64; static constexpr double commit_context_lifetime = 120;
    void keep_rows(const json& rows, const std::string& client) { json kept = json::array(); for (size_t i = 0; i < rows.size() && (int)i < rows_kept; i++) kept.push_back(rows[i]); last_rows_by_client[client] = kept; touch(client); }
    void touch(const std::string& client) {
        clients_by_recency.erase(std::remove(clients_by_recency.begin(), clients_by_recency.end(), client), clients_by_recency.end()); clients_by_recency.push_back(client);
        while ((int)clients_by_recency.size() > clients_kept) { std::string gone = clients_by_recency.front(); clients_by_recency.pop_front(); last_rows_by_client.erase(gone); last_commit_text.erase(gone); last_commit_at.erase(gone); asked_.erase(gone); }
    }
    // What the model said to a client's last few questions, for a commit to be held against (PersonalMemoryStore::objection):
    // a composition is sent clause by clause after all of them were asked.  Keys typed on replace what they go on from.
    struct Asked { std::string raw; std::vector<PersonalMemoryStore::Row> rows; std::vector<PersonalMemoryStore::Place> places; };
    std::map<std::string, std::deque<Asked>> asked_; static constexpr size_t asked_kept = 8;
    void keep_asked(const std::string& client, const std::string& raw, const std::vector<PersonalMemoryStore::Row>& rows, const std::vector<PersonalMemoryStore::Place>& places) {
        if (rows.empty()) return;
        auto& q = asked_[client]; q.erase(std::remove_if(q.begin(), q.end(), [&](const Asked& a) { return raw.compare(0, a.raw.size(), a.raw) == 0; }), q.end());
        q.push_back({raw, rows, places}); if (q.size() > asked_kept) q.pop_front(); }
    // Where remembered words could stand in the sentence just sent (PersonalMemoryStore::learn).
    const std::vector<PersonalMemoryStore::Place>* places(const std::string& client, const std::string& keys, const std::string& text) const {
        const auto it = asked_.find(client); if (it == asked_.end()) return nullptr;
        for (auto a = it->second.rbegin(); a != it->second.rend(); ++a) if (a->raw == keys) return code_points(text).size() == a->rows[0].readings.size() ? &a->places : nullptr;
        return nullptr; }
    // What was sent may be a part of what was asked, a piece picked.  Below 0: nothing at hand.
    double objection(const std::string& client, const std::string& keys, const std::string& text) const {
        const auto it = asked_.find(client); if (it == asked_.end()) return -1;
        const Asked* from = nullptr; size_t start = 0;
        for (auto& a : it->second) {
            if (from && from->raw == keys && a.raw != keys) continue;
            size_t syllables = 0, at = 0;
            for (; at + keys.size() <= a.raw.size() && a.raw.compare(at, keys.size(), keys) != 0; syllables++) { while (at < a.raw.size() && !bopomofo::ends_syllable(a.raw[at])) at++; at++; }
            if (at + keys.size() <= a.raw.size()) { from = &a; start = syllables; } }
        return from ? PersonalMemoryStore::objection(from->rows, start, text) : -1; }
    std::optional<json> decode(const std::string& client, const std::string& raw, const std::string& committed) {
        auto tokens = prev_sentence_tokens(committed, client); std::string ctx;
        if (!tokens.empty()) { ctx = "["; for (size_t i = 0; i < tokens.size(); i++) { if (i) ctx += ","; ctx += tokens[i]; } ctx += "]"; }
        return compose(raw, ctx);
    }
    void note_commit(const std::string& client, const std::string& text) { last_commit_text[client] = text; last_commit_at[client] = (double)unix_now(); touch(client); }
    void warm_up() { compose("u04vu/6", ""); compose("5j/ 2u6ru03g4jp6ej4", ""); aq_reset(handle); }
};

// ---------------------------------------------------------------- what every app's text service shares
// The engine is the one process every app's text service talks to, so the state that should hold in all apps lives
// here (windows/docs/input-mode-memory.md): not in HKCU, which a packaged app (Windows 11's Notepad) sees as a private
// copy of its own, so what the text service wrote there inside it held for that app only.
//   中/英 (設定「中英模式記憶」＝「全部程式共用」, the Mac's way): the lasting mode last chosen in any app.  In memory only:
//     an engine that starts anew (logon, or the settings app restarting it) has none, and the first text service to
//     ask gives it its own; 預設輸入模式 thus holds once per session, as on the Mac once per input method process.
//   記住上次選的標點: the symbol last picked from a punctuation's list, by key; kept in shared_state.json in the state
//     folder.  The first time, the values the text service used to keep in HKCU\Software\AquaDuo\PunctuationMemory are
//     taken over (the engine is no packaged app: it reads the real HKCU).
// The messages (aquatype-ui-shared-state/v1), answered at once on the connection's own thread rather than behind a
// decode in the dispatcher: the text service asks on activation and focus, and must never wait for the answer.
//   {"op":"get","client_id":C}                      -> {"op":"state","client_id":C,"ascii":true|false|null,"punctuation":{key:sym}}
//   {"op":"set","client_id":C,"ascii":bool}         (no answer)
//   {"op":"set","client_id":C,"punctuation":{key:sym}}   (no answer)
namespace contract { const char* shared_schema = "aquatype-ui-shared-state/v1"; }
class SharedState {
public:
    explicit SharedState(const std::wstring& dir) : path_(dir + L"\\shared_state.json") {
        try {
            const json j = json::parse(read_file(path_));
            if (j.contains("punctuation") && j["punctuation"].is_object())
                for (auto& [k, v] : j["punctuation"].items()) if (v.is_string() && valid(k, v.get<std::string>())) punct_[k] = v.get<std::string>();
            return;
        } catch (...) {}                                                 // none yet (or unreadable): from the registry, then a file of its own
        HKEY key = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\AquaDuo\\PunctuationMemory", 0, KEY_QUERY_VALUE, &key) == ERROR_SUCCESS) {
            for (DWORD i = 0;; i++) {
                wchar_t name[64], data[32]; DWORD nn = 64, dn = sizeof data, type = 0;
                if (RegEnumValueW(key, i, name, &nn, nullptr, &type, (BYTE*)data, &dn) != ERROR_SUCCESS) break;
                if (type != REG_SZ || dn < sizeof(wchar_t)) continue;
                std::wstring sym(data, dn / sizeof(wchar_t)); while (!sym.empty() && sym.back() == 0) sym.pop_back();
                const std::string k = narrow(name), v = narrow(sym); if (valid(k, v)) punct_[k] = v;
            }
            RegCloseKey(key);
            log("[engine] shared state: " + std::to_string(punct_.size()) + " remembered punctuation taken over from the registry");
        }
        save();
    }
    std::optional<ojson> handle(const json& j) {
        const std::string op = j.value("op", std::string());
        std::lock_guard<std::mutex> g(m_);
        if (op == "get") {
            ojson out; out["schema"] = contract::shared_schema; out["op"] = "state"; out["client_id"] = j.value("client_id", std::string());
            out["ascii"] = ascii_ ? ojson(*ascii_) : ojson(nullptr);
            ojson p = ojson::object(); for (auto& [k, v] : punct_) p[k] = v; out["punctuation"] = p;
            return out;
        }
        if (op != "set") { log("[engine] shared state: unknown op"); return std::nullopt; }
        if (j.contains("ascii") && j["ascii"].is_boolean()) ascii_ = j["ascii"].get<bool>();
        if (j.contains("punctuation") && j["punctuation"].is_object()) {
            bool changed = false;
            for (auto& [k, v] : j["punctuation"].items())
                if (v.is_string() && valid(k, v.get<std::string>()) && (punct_.size() < 256 || punct_.count(k)) && punct_[k] != v.get<std::string>()) { punct_[k] = v.get<std::string>(); changed = true; }
            if (changed) save();
        }
        return std::nullopt;
    }
private:
    // a key as the text service names it ("w:C[": ASCII), a symbol of a few characters
    static bool valid(const std::string& k, const std::string& v) {
        if (k.empty() || k.size() > 32 || v.empty() || v.size() > 32 || !valid_utf8(v)) return false;
        for (unsigned char c : k) if (c < 0x21 || c > 0x7E) return false;
        return true;
    }
    void save() {                                                        // the whole file, replaced at once
        ojson out; ojson p = ojson::object(); for (auto& [k, v] : punct_) p[k] = v; out["punctuation"] = p;
        const std::string s = out.dump(1) + "\n"; const std::wstring tmp = path_ + L".tmp";
        FILE* f = _wfopen(tmp.c_str(), L"wb"); if (!f) { log("[engine] shared state not saved"); return; }
        const bool ok = std::fwrite(s.data(), 1, s.size(), f) == s.size(); std::fclose(f);
        if (!ok || !MoveFileExW(tmp.c_str(), path_.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) { DeleteFileW(tmp.c_str()); log("[engine] shared state not saved"); }
    }
    std::wstring path_; std::mutex m_; std::optional<bool> ascii_; std::map<std::string, std::string> punct_;
};

// ---------------------------------------------------------------- the engine
static std::vector<int32_t> reading_ids(const json& row) { std::vector<int32_t> r; if (row.contains("reading") && row["reading"].is_array()) for (auto& v : row["reading"]) r.push_back(v.get<int32_t>()); return r; }

struct Engine {
    std::unique_ptr<AQDSFallbackStore> fallback; std::unique_ptr<CharKeyIndex> char_index; std::unique_ptr<DecoderSession> decoder;
    std::unique_ptr<CharFrequency> freq; std::unique_ptr<PersonalMemoryStore> memory;
    std::unique_ptr<SharedState> shared;                                  // 中/英 and remembered punctuation, for every app
    std::unique_ptr<EnglishWords> english;                                // 英文補完
    bool installed = false;                                               // serve-pipe: the engine every app talks to, which follows the machine's state

    // 運算方式 (windows/docs/compute-device-spec.md §3-§4): the installed engine reads the setting and the measurement once,
    // at start (the settings app restarts it when either changes), and puts the syllable model where §4.3 says.  The
    // battery is looked at again at each sentence's end: plugging in or out applies the same rules to the same
    // measurement.  Opening the GPU's session then happens on a thread of its own, and decodes go on on the CPU until it
    // is ready.  What it did, and why, goes to HKCU\Software\AquaDuo\ComputeState for the settings app.
    int compute_setting = aqtip::kComputeAuto; aqtip::ComputeMeasure measure; bool avx2 = true, battery = false;
    std::mutex compute_m; std::thread device_thread; std::atomic<bool> device_busy{false};
    void init_compute() {
        compute_setting = aqtip::Settings::load().compute_device; measure = aqtip::ComputeMeasure::load();
        avx2 = decoder_isa() == "avx2"; battery = aqtip::on_battery();
        std::string m = measure.valid ? "measured " + narrow(measure.date) + ": CPU " + std::to_string(measure.cpu_ms) + " ms a key, GPU "
                                        + (measure.gpu_ms > 0 ? std::to_string(measure.gpu_ms) + " ms" : "not usable") : "not measured";
        log("[engine] compute: setting " + std::to_string(compute_setting) + ", " + m + ", " + (avx2 ? "AVX2" : "no AVX2") + (battery ? ", on battery" : ""));
        if (measure.hardware_changed()) log("[engine] compute: the CPU or GPU is not the one measured; the settings app suggests measuring again");
        apply_compute(true);
    }
    void apply_compute(bool wait) {
        const aqtip::ComputeChoice c = aqtip::decide_compute(compute_setting, measure, avx2, battery);
        if (!c.gpu) { aq_set_device(decoder->handle, 0); note_compute(false, c.reason, ""); return; }
        auto open = [this, c] {
            const int got = aq_set_device(decoder->handle, 2);
            const char* err = got == 2 ? "" : aq_last_error();
            note_compute(got == 2, got == 2 ? c.reason : aqtip::gpu_missing(c.reason), err ? err : "");
        };
        if (wait) { open(); return; }
        if (device_thread.joinable()) device_thread.join();             // done: device_busy was clear
        device_busy = true;
        device_thread = std::thread([this, open] { open(); device_busy = false; });
    }
    void note_compute(bool gpu, aqtip::ComputeReason reason, const std::string& err) {
        std::lock_guard<std::mutex> g(compute_m);
        aqtip::ComputeState st; st.valid = true; st.setting = compute_setting; st.gpu = gpu; st.reason = reason; st.gpu_error = widen(err);
        if (gpu) if (char* n = aq_device_name(decoder->handle)) { st.gpu_name = widen(n); aq_free(n); }
        if (!st.save()) log("[engine] compute state not saved");
        log(std::string("[engine] compute: syllable model on the ") + (gpu ? "GPU (" + narrow(st.gpu_name) + ")" : "CPU") + ", reason " + std::to_string((int)reason)
            + (err.empty() ? "" : " (the GPU cannot be used: " + err + ")"));
    }
    // at a sentence's end (a commit), from the dispatcher's worker
    void check_power() {
        if (!installed || !decoder || compute_setting != aqtip::kComputeAuto || device_busy) return;
        const bool b = aqtip::on_battery(); if (b == battery) return;
        battery = b; log(b ? "[engine] compute: on battery" : "[engine] compute: plugged in");
        apply_compute(false);
    }
    ~Engine() { if (device_thread.joinable()) device_thread.join(); }

    // Low impact (windows/docs/compute-device-spec.md §5.4): while a full-screen program runs (screen.h), on whichever
    // screen - a game on one, a chat typed on another - the decoder uses two threads and the fast tier; it gets them back
    // once that program is gone.  Asked before a decode, at most once a second; the dispatcher's worker, the thread that
    // decodes, is the only caller.
    bool low_impact = false; ULONGLONG low_checked = 0;
    void check_low_impact() {
        if (!installed || !decoder) return;
        const ULONGLONG now = GetTickCount64(); if (low_checked && now - low_checked < 1000) return; low_checked = now;
        const bool full = full_screen().any;
        if (full == low_impact) return;
        low_impact = full; aq_set_low_impact(decoder->handle, full ? 1 : 0);
        log(full ? "[engine] a full-screen program is running: two threads and the fast tier" : "[engine] no full-screen program: threads and tier as before");
    }

    ojson respond(const contract::Request& req) {
        using namespace contract;
        size_t limit = (size_t)req.max_candidates; std::vector<Candidate> output; std::unordered_map<std::string, size_t> index_by_text;
        auto add = [&](const std::string& text, const char* source, std::optional<int> consumed = std::nullopt) {
            if (text.empty() || !is_cjk(text)) return;
            const std::string key = consumed ? text + "#" + std::to_string(*consumed) : text;
            auto it = index_by_text.find(key);
            if (it != index_by_text.end()) { auto& p = output[it->second].provenance; if (std::find(p.begin(), p.end(), source) == p.end()) p.push_back(source); }
            else if (output.size() < limit) { index_by_text[key] = output.size(); output.push_back({text, {source}, consumed}); }
        };
        std::string visible = visible_path; std::optional<json> model_top;
        struct ModelRow { std::string text; std::vector<std::string> sounds; }; std::vector<ModelRow> model_rows;   // each row shown, with the keys of each of its readings
        // One syllable typed: the model reads some characters as the Mainland does (期 ㄑㄧ, 微 ㄨㄟ) and puts them first.  A
        // character typed by a reading Taiwan does not give it (CharKeyIndex::is_demoted) is not taken from the model; it
        // comes with the table's characters, after the ones that read so (七 妻 before 期).  Words and sentences are the model's.
        std::string one_syllable; { std::string pending; int n = 0;
            for (char k : req.raw_keys) { pending += k; if (bopomofo::ends_syllable(k)) { std::string keys; for (char c : pending) if (c != ' ') keys += c;
                if (!keys.empty()) { n++; one_syllable = keys; } pending.clear(); } }
            if (n != 1 || !pending.empty()) one_syllable.clear(); }
        auto from_model = [&](const std::string& t) { return one_syllable.empty() || !char_index || code_points(t).size() != 1 || !char_index->is_demoted(one_syllable, t); };
        if (decoder) if (auto rows = decoder->decode(req.client_id, req.raw_keys, req.committed)) {
            rerank_by_lexicon(*rows);
            visible = decoder_visible_path; decoder->keep_rows(*rows, req.client_id);
            if (!rows->empty()) model_top = (*rows)[0];
            const int64_t now = unix_now();
            if (memory) for (auto& t : memory->exact_recall(req.raw_keys, now)) add(t, src_memory);
            limit = (size_t)std::min(req.max_candidates, decoder->candidate_budget()) + output.size();
            std::set<std::string> model_texts; for (auto& row : *rows) if (row.contains("text") && row["text"].is_string()) model_texts.insert(row["text"].get<std::string>());
            std::vector<PersonalMemoryStore::Fused> fused_rows(rows->size()); std::vector<PersonalMemoryStore::Row> said;
            if (memory) {
                for (auto& row : *rows) said.push_back({code_points(row.value("text", std::string())), reading_ids(row), row.value("score", 0.0)});
                fused_rows = memory->fuse(said, now, [&](const std::string& t, const std::vector<int32_t>& rd) { return dictionary_word(t, rd); }); }
            for (size_t rank = 0; rank < rows->size(); rank++) { const json& row = (*rows)[rank]; if (!row.contains("text") || !row["text"].is_string()) continue;
                const std::string text = row["text"].get<std::string>(); const std::string& fused = fused_rows[rank].text; const bool before = fused_rows[rank].before; { ModelRow m{text, {}}; for (int32_t id : reading_ids(row)) m.sounds.push_back(decoder->keys_of_reading(id).value_or("?")); model_rows.push_back(std::move(m)); }
                const bool has = !fused.empty(), first = has && before && (rank == 0 || !model_texts.count(fused));
                if (first && from_model(fused)) add(fused, src_model);
                if (from_model(text)) add(text, src_model);
                if (has && !first && from_model(fused)) add(fused, src_model); }
            // the places count for what is learned only when the person saw this sentence first, not one of the same keys from before
            if (memory && !fused_rows.empty()) { const auto& top = fused_rows[0]; const bool shown = !output.empty() && !output[0].consumed && output[0].text == (!top.text.empty() && top.before ? top.text : (*rows)[0].value("text", std::string()));
                decoder->keep_asked(req.client_id, req.raw_keys, said, shown ? top.places : std::vector<PersonalMemoryStore::Place>()); }
        }
        limit = SIZE_MAX;
        const std::string& raw = req.raw_keys; const int raw_count = (int)raw.size();

        struct Syl { std::string keys; int raw_count; }; std::vector<Syl> syllables; std::string pending;
        for (char k : raw) { pending += k;
            if (bopomofo::ends_syllable(k)) { std::string keys; for (char c : pending) if (c != ' ') keys += c;
                if (keys.empty() && !syllables.empty()) syllables.back().raw_count += (int)pending.size(); else syllables.push_back({keys, (int)pending.size()});
                pending.clear(); } }
        auto consumed = [&](size_t count) -> std::optional<int> { int used = 0; for (size_t i = 0; i < count; i++) used += syllables[i].raw_count; return used == raw_count ? std::nullopt : std::optional<int>(used); };
        auto every_tone = [&](const std::string& base) { std::vector<std::string> out; if (!char_index || base.empty()) return out; std::set<std::string> seen;
            std::vector<std::string> qs = {base}; for (char t : bopomofo::tone_keys) qs.push_back(base + t);
            for (auto& q : qs) for (auto& c : char_index->chars(q)) if (seen.insert(c).second) out.push_back(c); return out; };
        auto chars_with_tolerance = [&](const std::string& syl) -> std::vector<std::string> {
            if (!char_index || syl.empty()) return {};
            const auto& exact = char_index->chars(syl); if (!exact.empty()) return exact;
            std::string keys = syl; if (bopomofo::is_tone(keys.back())) keys.pop_back();
            auto blind = every_tone(keys); if (!blind.empty()) return blind;
            auto uni = [&](const std::vector<std::string>& variants) { std::set<std::string> seen; std::vector<std::string> out;
                for (auto& v : variants) for (auto& c : char_index->chars(v)) if (seen.insert(c).second) out.push_back(c); return out; };
            std::vector<std::string> nv; for (size_t i = 0; i < syl.size(); i++) { auto it = bopomofo::neighbours().find(syl[i]); if (it == bopomofo::neighbours().end()) continue; for (char n : it->second) { std::string v = syl; v[i] = n; nv.push_back(v); } }
            auto nb = uni(nv); if (!nb.empty()) return nb;
            std::vector<std::string> sv; for (size_t i = 0; i + 1 < syl.size(); i++) { std::string v = syl; std::swap(v[i], v[i + 1]); sv.push_back(v); }
            auto sw = uni(sv); if (!sw.empty()) return sw;
            std::vector<std::string> dv; for (size_t i = 0; i < syl.size(); i++) { std::string v = syl; v.erase(i, 1); dv.push_back(v); }
            return uni(dv);
        };
        struct Piece { std::string keys; std::optional<int> consumed; }; std::vector<Piece> model_syllables;
        if (decoder && model_top && model_top->contains("reading") && model_top->contains("char_ends") && (*model_top)["reading"].size() == (*model_top)["char_ends"].size()) {
            const json& rd = (*model_top)["reading"]; const json& en = (*model_top)["char_ends"];
            for (size_t i = 0; i < rd.size(); i++) { auto k = decoder->keys_of_reading(rd[i].get<int>()); const int end = en[i].get<int>();
                if (!k || end < 0 || end >= raw_count) { model_syllables.clear(); break; }
                model_syllables.push_back({*k, end + 1 == raw_count ? std::nullopt : std::optional<int>(end + 1)}); }
        }
        struct Word { std::string text; std::optional<int> consumed; double weight; }; std::vector<Word> words;
        struct Ch { std::string text; std::optional<int> consumed; bool minor = false; }; std::vector<Ch> chars;
        auto add_words = [&](const std::vector<Piece>& pieces) {
            if (pieces.size() < 2) return;
            for (size_t count = std::min<size_t>(pieces.size(), 6); count >= 2; count--) { std::string piece; for (size_t i = 0; i < count; i++) piece += pieces[i].keys;
                std::vector<AQDSCandidate> rows; try { rows = fallback->exact_rows(piece, 4096); } catch (...) { continue; }
                if (rows.empty()) continue;
                for (auto& r : rows) words.push_back({r.text, pieces[count - 1].consumed, r.weight});
                break; }
        };
        { std::vector<Piece> ps; for (size_t i = 0; i < syllables.size(); i++) ps.push_back({syllables[i].keys, consumed(i + 1)}); add_words(ps); }
        if (words.empty()) add_words(model_syllables);
        std::vector<std::string> typing;
        if (!syllables.empty() && char_index && !char_index->chars(syllables[0].keys).empty()) { for (auto& c : char_index->chars(syllables[0].keys)) chars.push_back({c, consumed(1), char_index->is_minor(syllables[0].keys, c)}); }
        else if (syllables.empty() && !(typing = every_tone(pending)).empty()) { for (auto& c : typing) chars.push_back({c, std::nullopt}); }
        else if (!model_syllables.empty() && char_index && !char_index->chars(model_syllables[0].keys).empty()) { for (auto& c : char_index->chars(model_syllables[0].keys)) chars.push_back({c, model_syllables[0].consumed, char_index->is_minor(model_syllables[0].keys, c)}); }
        else if (!syllables.empty()) { for (auto& c : chars_with_tolerance(syllables[0].keys)) chars.push_back({c, consumed(1)}); }
        std::stable_sort(words.begin(), words.end(), [&](const Word& a, const Word& b) { int ca = a.consumed.value_or(raw_count), cb = b.consumed.value_or(raw_count); if (ca != cb) return ca > cb; return a.weight > b.weight; });
        for (auto& w : words) add(w.text, src_aqds, w.consumed);
        const std::string first_sound = !syllables.empty() ? syllables[0].keys : std::string();
        if (freq && freq->ok) std::stable_sort(chars.begin(), chars.end(), [&](const Ch& a, const Ch& b) {
            int ca = a.consumed.value_or(raw_count), cb = b.consumed.value_or(raw_count); if (ca != cb) return ca > cb;
            const int ra = common_rank(first_sound, a.text), rb = common_rank(first_sound, b.text); if (ra != rb) return ra < rb;
            auto oa = freq->order(a.text), ob = freq->order(b.text); if (oa.first != ob.first) return oa.first < ob.first; if (a.minor != b.minor) return b.minor; if (oa.second != ob.second) return oa.second < ob.second; return a.text < b.text; });
        for (auto& c : chars) add(c.text, src_chars, c.consumed);

        // The order the person sees (windows/docs/candidate-order.md): their own picks; the model's first few; what sounds
        // exactly as typed and is in common use; the rest of the model's, guesses at mistyped keys among them; the rest.
        // Only when every syllable is finished: before its tone is typed, nothing is known to sound as typed.
        if (std::vector<std::string> typed; pending.empty() && !syllables.empty()) {
            for (auto& s : syllables) typed.push_back(s.keys);
            std::unordered_map<std::string, int> place;               // text -> its place among the common ones: the model's as it ranks them, words, then 詞＋語助詞
            auto put = [&](const std::string& t) { place.emplace(t, (int)place.size()); };
            if (typed.size() == 1) {
                // the very common ones, then the particles, the other common ones, and what is only said so; each as the
                // model ranks them (it knows the text before), then as common as they are.  A particle the model itself reads
                // so counts as read so.
                std::vector<std::pair<int, std::string>> common;
                auto take = [&](const std::string& sound, const std::string& ch, bool model) { const int r = common_rank(sound, ch); if (r == INT_MAX) return;
                    const bool particle = char_index && char_index->particle_chars.count(ch), said = r >= common_char;
                    common.push_back({r < very_common ? 0 : !particle ? common_char : !said ? r : model ? r - common_char + very_common : r + 1, ch}); };
                for (auto& m : model_rows) if (m.sounds.size() == 1 && same_sound(m.sounds[0], typed[0])) take(m.sounds[0], m.text, true);
                for (auto& c : chars) if (!c.consumed) take(typed[0], c.text, false);
                std::stable_sort(common.begin(), common.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
                for (auto& c : common) put(c.second);
            } else {
                std::map<std::string, std::set<std::string>> known;   // keys -> the words of the dictionary in common use
                auto words_of = [&](const std::vector<std::string>& sounds) -> const std::set<std::string>& {
                    std::string keys; for (auto& s : sounds) keys += s; auto it = known.find(keys); if (it != known.end()) return it->second;
                    std::set<std::string> found; if (fallback) try { for (auto& r : fallback->exact_rows(keys, 4096)) if (r.weight >= common_word) found.insert(r.text); } catch (...) {}
                    return known.emplace(keys, std::move(found)).first->second; };
                for (auto& m : model_rows) if (same_sounds(m.sounds, typed, typed.size()) && m.sounds.size() == typed.size() && words_of(m.sounds).count(m.text)) put(m.text);
                const std::set<std::string>& exact = words_of(typed);
                for (auto& w : words) if (!w.consumed && exact.count(w.text)) put(w.text);
                for (auto& t : with_particle(typed, model_rows, exact.empty())) { put(t); add(t, src_chars); }
            }
            size_t models = 0; std::vector<std::pair<std::pair<int, int>, size_t>> order;
            for (size_t i = 0; i < output.size(); i++) { const Candidate& c = output[i]; const bool model = c.provenance[0] == src_model; const auto p = place.find(c.text);
                const int tier = c.provenance[0] == src_memory ? 0 : model && models < model_first() ? 1 : !c.consumed && p != place.end() ? 2 : model ? 3 : 4; models += model;
                order.push_back({{tier, tier == 2 ? p->second : 0}, i}); }
            std::stable_sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
            std::vector<Candidate> sorted; for (auto& o : order) sorted.push_back(std::move(output[o.second])); output = std::move(sorted);
        }

        ojson out; out["schema"] = response_schema; out["client_id"] = req.client_id; out["client_generation"] = req.generation; out["raw_keys"] = req.raw_keys;
        out["raw_identity"] = req.raw_identity; out["context_identity"] = req.context_identity; out["visible_path"] = visible; out["candidates"] = ojson::array();
        for (auto& c : output) { ojson o; o["text_utf8"] = c.text; o["provenance"] = c.provenance; if (c.consumed) o["consumed_keys"] = *c.consumed; out["candidates"].push_back(o); }
        return out;
    }

    // ---- what respond's order goes by
    static size_t model_first() { static const size_t n = [] { const char* e = std::getenv("AQ_MODEL_FIRST"); return e ? (size_t)std::max(0, std::atoi(e)) : (size_t)2; }(); return n; }
    static constexpr int very_common = 1500;          // where a 語助詞 comes among the characters of its sound: after 位 味, before 尉
    static constexpr int common_char = 4000;          // the 4,000 commonest characters (the Ministry's table of common ones has 4,808)
    bool dictionary_word(const std::string& text, const std::vector<int32_t>& readings) const {
        std::string keys; for (int32_t id : readings) { const auto k = decoder->keys_of_reading(id); if (!k) return false; keys += *k; }
        if (fallback) try { for (auto& r : fallback->exact_rows(keys, 4096)) if (r.weight >= common_word && r.text == text) return true; } catch (...) {}
        return false; }
    static constexpr double common_word = 1000;       // a dictionary word people use: its other two sources list 金天 and 好饁, with counts under a hundred
    // A character's place among the common ones of a sound; INT_MAX when it is not one: rare, or rare in this reading (不
    // ㄈㄡˇ).  A 語助詞 always is, however rarely it is written, and after the others where it is only said so.
    int common_rank(const std::string& sound, const std::string& ch) const {
        const auto o = freq && freq->ok ? freq->order(ch) : std::pair<int, int>{2, INT_MAX};
        if (char_index) if (const auto p = char_index->particle_chars.find(ch); p != char_index->particle_chars.end() && has_sound(sound, ch)) {
            if (char_index->spoken.count(sound + "\t" + ch)) return common_char + p->second;
            return o.first == 0 && o.second < very_common ? o.second : very_common + p->second; }                        // 嗎 吧 啊 are among the commonest as they are
        return o.first == 0 && o.second < common_char && !(char_index && char_index->is_minor(sound, ch)) ? o.second : INT_MAX;
    }
    bool has_sound(const std::string& sound, const std::string& ch) const { const auto& c = char_index->chars(sound); return std::find(c.begin(), c.end(), ch) != c.end(); }
    // Two sounds, taken as one where 發音容錯 takes their keys as one (AQ_FUZZY: "p/ 0; 5y th gn")
    static bool same_sound(const std::string& a, const std::string& b) {
        static const std::vector<std::pair<char, char>> alike = [] { std::vector<std::pair<char, char>> v; const char* e = std::getenv("AQ_FUZZY"); const std::string s = e ? e : "p/ 0; 5y th gn";
            for (size_t i = 0; i + 1 < s.size(); i += 3) v.push_back({s[i], s[i + 1]}); return v; }();
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); i++) if (a[i] != b[i] && std::none_of(alike.begin(), alike.end(), [&](const auto& p) { return (a[i] == p.first && b[i] == p.second) || (a[i] == p.second && b[i] == p.first); })) return false;
        return true;
    }
    static bool same_sounds(const std::vector<std::string>& a, const std::vector<std::string>& b, size_t n) {
        if (a.size() < n || b.size() < n) return false; for (size_t i = 0; i < n; i++) if (!same_sound(a[i], b[i])) return false; return true;
    }
    // 詞＋語助詞: 對欸, 是噢, 好耶 are in no dictionary, and the model hardly ranks them.  When the last syllable sounds like
    // a particle that can end a sentence, the likeliest reading of the rest is offered with each particle of that sound (up
    // to three): of one syllable the commonest character (是, not the 事 of the model's 事宜), of more what the model's rows
    // for these keys begin with.  A sound common characters have too (ㄧㄝˋ: 葉 業) only when there is no word of these
    // sounds, and not in a long sentence.
    template <class Rows> std::vector<std::string> with_particle(const std::vector<std::string>& typed, const Rows& rows, bool no_word) const {
        std::vector<std::string> out; if (!char_index) return out;
        const auto here = char_index->particles.find(typed.back()); if (here == char_index->particles.end()) return out;
        std::vector<std::string> ends; for (auto& p : here->second) if (p.final && ends.size() < 3) ends.push_back(p.text);
        const size_t n = typed.size() - 1; std::string stem;
        if (ends.empty()) { if (n != 1 || typed[0] != typed[1]) return out; for (auto& p : here->second) out.push_back(p.text + p.text); return out; }   // 嗯嗯
        const auto& others = char_index->chars(typed.back());
        const bool own_sound = std::none_of(others.begin(), others.end(), [&](const std::string& c) { return !char_index->particle_chars.count(c) && common_rank(typed.back(), c) < INT_MAX; });
        if (!own_sound && (!no_word || typed.size() > 3)) return out;
        if (n == 1) { int best = INT_MAX; for (auto& ch : char_index->chars(typed[0])) if (const int r = common_rank(typed[0], ch); r < best) { best = r; stem = ch; } }
        else for (auto& m : rows) if (m.sounds.size() == typed.size() && same_sounds(m.sounds, typed, n)) if (const auto c = code_points(m.text); c.size() == typed.size()) { stem = utf8(c, 0, n); break; }
        if (!stem.empty()) for (auto& e : ends) out.push_back(stem + e);
        return out;
    }

    // A short input is one word, and with no sentence around it the model leans on whatever its web text spelled most:
    // 南德 over 難得, 寫的 over 寫得.  The dictionary knows which spellings are words and how common they are, so a
    // candidate of two to four characters that the dictionary lists for its own reading gains up to `weight` (log of its
    // count, full at 100 000; 4, the best of 2 / 3 / 4 on the porting evaluation, with no loss on whole sentences).  Longer candidates are sentences, where the model's context decides.  AQ_LEXICON_WEIGHT:
    // 0 turns it off.
    void rerank_by_lexicon(json& rows) const {
        static const double weight = [] { const char* e = std::getenv("AQ_LEXICON_WEIGHT"); return e ? std::atof(e) : 4.0; }();
        if (weight <= 0 || !fallback || !decoder) return;
        std::unordered_map<std::string, std::vector<AQDSCandidate>> cache;
        std::vector<std::pair<double, size_t>> order;
        for (size_t i = 0; i < rows.size(); i++) {
            json& r = rows[i]; double s = r.value("score", 0.0);
            const std::string text = r.value("text", std::string()); const size_t n = code_points(text).size();
            const std::vector<int32_t> rd = reading_ids(r);
            if (n >= 2 && n <= 4 && rd.size() == n) {
                std::string keys; bool ok = true;
                for (int32_t id : rd) { auto k = decoder->keys_of_reading(id); if (!k) { ok = false; break; } keys += *k; }
                if (ok) {
                    auto it = cache.find(keys);
                    if (it == cache.end()) { std::vector<AQDSCandidate> found; try { found = fallback->exact_rows(keys, 4096); } catch (...) {} it = cache.emplace(keys, std::move(found)).first; }
                    for (const auto& w : it->second) if (w.text == text) { s += weight * std::min(1.0, std::log10(1.0 + std::max(0.0, w.weight)) / 5.0); r["score"] = s; break; }
                }
            }
            order.push_back({s, i});
        }
        std::stable_sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        json sorted = json::array(); for (auto& [s, i] : order) sorted.push_back(rows[i]); rows = std::move(sorted);
    }

    // What a right click took out of the memory, for the next one to put back: here only, never in a file, the last few,
    // and gone once that client sends something.
    struct Forgotten { std::string client_id, event_id; PersonalMemoryStore::Taken rows; };
    std::deque<Forgotten> forgotten; static constexpr size_t forgotten_kept = 16;
    ojson forget(const contract::Forget& f) {
        bool done = false;
        const auto it = std::find_if(forgotten.begin(), forgotten.end(), [&](const Forgotten& o) { return o.client_id == f.client_id && o.event_id == f.event_id; });
        if (memory && f.op == "forget" && it == forgotten.end()) {
            Forgotten o{f.client_id, f.event_id, {}}; done = memory->forget(f.raw_keys, f.text, &o.rows);
            if (!o.rows.empty()) { forgotten.push_back(std::move(o)); if (forgotten.size() > forgotten_kept) forgotten.pop_front(); }
        } else if (memory && f.op == "restore" && it != forgotten.end()) { done = memory->restore(it->rows); if (done) forgotten.erase(it); }
        ojson a; a["schema"] = contract::forget_schema; a["op"] = f.op; a["client_id"] = f.client_id; a["event_id"] = f.event_id; a["done"] = done;
        return a;
    }

    ojson commit(const contract::Commit& ev) {
        double effective = 0;
        forgotten.erase(std::remove_if(forgotten.begin(), forgotten.end(), [&](const Forgotten& o) { return o.client_id == ev.client_id; }), forgotten.end());
        if (decoder) {
            remember_commit(ev); decoder->note_commit(ev.client_id, ev.text); decoder->end_sentence(); check_power();
            effective = memory ? memory->count(ev.raw_keys, ev.text) : 0;
        }
        ojson a; a["schema"] = contract::ack_schema; a["client_id"] = ev.client_id; a["event_id"] = ev.event_id; a["raw_identity"] = ev.raw_identity; a["status"] = "RECORDED"; a["effective_count"] = effective;
        return a;
    }
    void remember_commit(const contract::Commit& ev) {
        if (!memory) return;
        const int64_t now = ev.timestamp; const std::string& text = ev.text; const std::string& typed = ev.raw_keys;
        std::vector<int32_t> readings;
        auto it = decoder->last_rows_by_client.find(ev.client_id);
        if (it != decoder->last_rows_by_client.end()) for (auto& r : it->second) if (r.contains("text") && r["text"] == text) { readings = reading_ids(r); break; }
        const std::vector<int32_t> typed_readings = decoder->readings(typed);
        if (readings.empty()) readings = typed_readings;
        const std::string clean = (!readings.empty() && typed_readings == readings) ? typed : "";
        memory->transaction([&] { if (const auto* places = decoder->places(ev.client_id, typed, text)) memory->learn(text, *places); memory->note_outcome(ev.client_id, typed, text, now); memory->record(text, typed, clean, readings, now, decoder->objection(ev.client_id, typed, text)); });
    }
};

// ---------------------------------------------------------------- arguments, serving
struct Args {
    std::map<std::string, std::string> values; std::set<std::string> flags;
    Args(int argc, char** argv) { for (int i = 1; i < argc;) { std::string k = argv[i]; if (k.rfind("--", 0) == 0 && i + 1 < argc && std::string(argv[i + 1]).rfind("--", 0) != 0) { values[k] = argv[i + 1]; i += 2; } else { flags.insert(k); i++; } } }
    std::string required(const std::string& k) const { auto it = values.find(k); if (it == values.end() || it->second.empty()) throw contract::invalid("missing " + k); return it->second; }
    const char* get(const std::string& k) const { auto it = values.find(k); return it == values.end() ? nullptr : it->second.c_str(); }
};

static aq_decoder* g_maintain = nullptr;
static void emit(const ojson& v) { std::string s = v.dump() + "\n"; std::fwrite(s.data(), 1, s.size(), stdout); std::fflush(stdout); if (g_maintain) aq_maintain(g_maintain); }

// One line of the protocol: the reply to write back, if any.  A line that fails is answered with a failure addressed to
// whatever of its request can still be read; a line that cannot be read that far gets no reply.
static std::optional<ojson> handle_line(Engine& engine, const std::string& line) {
    json j;
    try {
        j = json::parse(line);
        const std::string schema = j.at("schema").get<std::string>();
        if (schema == contract::request_schema) { auto r = contract::Request::parse(j); r.validate(); return engine.respond(r); }
        if (schema == contract::commit_schema) { auto c = contract::Commit::parse(j); c.validate(); return engine.commit(c); }
        if (schema == contract::forget_schema) { auto f = contract::Forget::parse(j); f.validate(); return engine.forget(f); }
        log("[engine] unknown message schema"); return std::nullopt;
    } catch (const std::exception& ex) {
        // What was wrong, never the message: the parser's own words quote it, which is what somebody typed.
        const auto* bad = dynamic_cast<const json::exception*>(&ex); const std::string why = bad ? "message not understood (json " + std::to_string(bad->id) + ")" : ex.what();
        log("[engine] request failed: " + why);
        if (!j.is_object()) return std::nullopt;
        auto str = [&](const char* k) { return j.contains(k) && j[k].is_string() ? j[k].get<std::string>() : std::string(); };
        ojson f; f["schema"] = contract::failure_schema; f["client_id"] = str("client_id");
        f["client_generation"] = j.contains("client_generation") && j["client_generation"].is_number_unsigned() ? j["client_generation"].get<uint64_t>() : 0;
        f["raw_identity"] = str("raw_identity"); if (j.contains("event_id") && j["event_id"].is_string()) f["event_id"] = j["event_id"]; f["reason"] = why;
        return f;
    }
}

// ---- one worker answers every line, from every connection, in order.  The decoder is single-threaded, so a request
// that arrives while the same client's previous one is still decoding stops that one (aq_abort: the decoder halts at its
// next step and its answer is dropped), and a request with a newer one from the same client already waiting is skipped:
// the person stopped typing on the newest keys, and that answer should not wait behind answers nobody will look at.
// Commits and other lines are never skipped.  The between-keystroke housekeeping runs after each answer is written.
// A machine slower than the typing (windows/docs/compute-device-spec.md §5.5): once a client's decode has been stopped by
// its next key, its next request waits until the keys have paused for kTypingPause (counted from its arrival) before it
// starts; a newer key in that time takes its place, so the key in between, which would be stopped anyway, is never
// decoded.  It ends with the first decode that runs to its end; a machine that keeps up never waits.
class Dispatcher {
public:
    using Reply = std::function<void(const std::string&)>;
    explicit Dispatcher(Engine& e) : engine_(e) {}
    // gone: whether the connection has been given up, so that nobody is left to answer
    void push(std::string line, Reply reply, std::function<bool()> gone = [] { return false; }) {
        std::string client; bool request = false;
        try { const json j = json::parse(line); const std::string schema = j.value("schema", std::string());
            if (schema == contract::shared_schema) {              // answered here and now, never behind a decode
                if (engine_.shared) if (auto r = engine_.shared->handle(j)) { try { reply(r->dump() + "\n"); } catch (...) {} }
                return; }
            if (schema == EnglishWords::schema) {                 // so is 英文補完: a lookup, which leaves the decoder alone
                if (engine_.english) if (auto r = engine_.english->handle(j)) { try { reply(r->dump() + "\n"); } catch (...) {} }
                return; }
            request = schema == contract::request_schema; client = j.value("client_id", std::string()); } catch (...) {}
        std::lock_guard<std::mutex> g(m_);
        if (request && running_request_ && running_client_ == client && engine_.decoder) aq_abort(engine_.decoder->handle);
        q_.push_back({std::move(line), std::move(reply), std::move(gone), std::move(client), request, std::chrono::steady_clock::now()}); cv_.notify_one();
    }
    void run() {                                   // the worker; returns once stopped and drained
        for (;;) {
            Job job;
            {   std::unique_lock<std::mutex> l(m_); cv_.wait(l, [&] { return !q_.empty() || stop_; }); if (q_.empty()) return;
                job = std::move(q_.front()); q_.pop_front();
                auto newer = [&] { return std::any_of(q_.begin(), q_.end(), [&](const Job& o) { return o.request && o.client == job.client; }); };
                if (job.request && (newer() || job.gone())) continue;
                if (job.request && behind_.count(job.client) && cv_.wait_until(l, job.at + kTypingPause, [&] { return stop_ || newer(); }) && newer()) continue;
                running_request_ = job.request; running_client_ = job.client; }
            if (job.request) engine_.check_low_impact();
            g_decode_aborted = false; std::optional<ojson> reply = handle_line(engine_, job.line); const bool aborted = g_decode_aborted;
            if (job.request) { if (aborted) behind_.insert(job.client); else behind_.erase(job.client); }
            { std::lock_guard<std::mutex> g(m_); running_request_ = false; running_client_.clear(); }
            if (reply && !aborted) { try { job.reply(reply->dump() + "\n"); } catch (...) {} }
            if (!aborted && g_maintain) aq_maintain(g_maintain);
        }
    }
    void stop() { std::lock_guard<std::mutex> g(m_); stop_ = true; cv_.notify_all(); }
private:
    struct Job { std::string line; Reply reply; std::function<bool()> gone; std::string client; bool request = false; std::chrono::steady_clock::time_point at; };
    static constexpr std::chrono::milliseconds kTypingPause{40};
    Engine& engine_; std::mutex m_; std::condition_variable cv_; std::deque<Job> q_;
    bool stop_ = false, running_request_ = false; std::string running_client_;
    std::set<std::string> behind_;                 // clients whose last decode was stopped by a newer key (the worker's own)
};

// ---- serve-pipe: one engine for every input method instance of this user.  Each app that loads the text service
// connects to the pipe; a thread per connection reads its lines into the dispatcher, whose worker writes each answer
// back on the connection it came in on.  Reads and writes of one connection run on different threads, so the pipe is
// overlapped: a synchronous handle would hold the answer's write behind the pending read.
// Its name is identity.h's engine_pipe_name().
// Owned by the user (the text service refuses a pipe that is anyone else's); the user and SYSTEM full access;
// AppContainer apps (the Store apps the text service is loaded into) read/write; low integrity allowed to write, since
// browsers' sandboxed processes run there.
static bool pipe_security(SECURITY_ATTRIBUTES* sa) {
    const std::wstring sid = aqtip::user_sid(); if (sid.empty()) return false;
    const std::wstring sddl = L"O:" + sid + L"D:P(A;;GA;;;SY)(A;;GA;;;" + sid + L")(A;;GRGW;;;AC)S:(ML;;NW;;;LW)";
    PSECURITY_DESCRIPTOR sd = nullptr;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(), SDDL_REVISION_1, &sd, nullptr)) return false;
    sa->nLength = sizeof(*sa); sa->lpSecurityDescriptor = sd; sa->bInheritHandle = FALSE; return true;   // kept for the life of the process
}
// One overlapped read (op 0), write (1) or connect (2), waited for: at most ms, after which it is taken back.
static bool pipe_io(HANDLE p, int op, void* buf, DWORD n, DWORD* done, DWORD ms = INFINITE) {
    OVERLAPPED ov{}; ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr); if (!ov.hEvent) return false;
    DWORD got = 0; BOOL ok = op == 0 ? ReadFile(p, buf, n, nullptr, &ov) : op == 1 ? WriteFile(p, buf, n, nullptr, &ov) : ConnectNamedPipe(p, &ov);
    const DWORD e = ok ? ERROR_SUCCESS : GetLastError();
    if (!ok && op == 2 && e == ERROR_PIPE_CONNECTED) ok = TRUE;
    else if (!ok && e == ERROR_IO_PENDING) { if (WaitForSingleObject(ov.hEvent, ms) != WAIT_OBJECT_0) CancelIoEx(p, &ov); ok = GetOverlappedResult(p, &ov, &got, TRUE); }
    else if (ok) GetOverlappedResult(p, &ov, &got, TRUE);
    CloseHandle(ov.hEvent); if (done) *done = got; return ok != FALSE;
}
struct PipeConnection {                            // closed once neither its reader nor a pending answer holds it
    HANDLE p; std::mutex write_lock; std::atomic<bool> gone{false};
    explicit PipeConnection(HANDLE h) : p(h) {}
    ~PipeConnection() { DisconnectNamedPipe(p); CloseHandle(p); }
    // The one worker writes everybody's answers, so a program that does not read its own (hung, or put to sleep by Windows)
    // must not hold up the rest: the pipe takes several answers unread, and after a second more the connection is given up.
    // Its text service connects again at the next key.
    void write(const std::string& s) {
        std::lock_guard<std::mutex> g(write_lock); if (gone) return; DWORD w = 0;
        if (pipe_io(p, 1, (void*)s.data(), (DWORD)s.size(), &w, 1000) && w == s.size()) return;
        gone = true; DisconnectNamedPipe(p);                                 // its reader ends too
    }
};
static constexpr size_t kMaxLine = 1 << 20;        // a thousand times the longest question
static int serve_pipe(Engine& engine, const std::wstring& name) {
    SECURITY_ATTRIBUTES sa{};
    if (!pipe_security(&sa)) { log("[engine] cannot build the pipe's security descriptor"); return 1; }   // never serve keys on a default one
    Dispatcher dispatcher(engine); std::thread worker([&] { dispatcher.run(); });
    bool first = true;
    while (true) {
        HANDLE p = CreateNamedPipeW(name.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | (first ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0), PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
                                    PIPE_UNLIMITED_INSTANCES, 1 << 16, 1 << 16, 0, &sa);
        if (p == INVALID_HANDLE_VALUE) {
            if (first && GetLastError() == ERROR_ACCESS_DENIED) { log("[engine] another engine already serves " + narrow(name)); dispatcher.stop(); worker.join(); return 0; }
            log("[engine] cannot create pipe (error " + std::to_string(GetLastError()) + ")"); Sleep(1000); continue;
        }
        if (first) { log("[engine] serving " + narrow(name)); first = false; }
        if (!pipe_io(p, 2, nullptr, 0, nullptr)) { CloseHandle(p); continue; }
        auto conn = std::make_shared<PipeConnection>(p);
        std::thread([&dispatcher, conn] {
            std::string pending; char buf[8192]; DWORD got = 0;
            try { while (pipe_io(conn->p, 0, buf, sizeof buf, &got) && got > 0) {
                pending.append(buf, got); size_t nl;
                while ((nl = pending.find('\n')) != std::string::npos) {
                    std::string line = pending.substr(0, nl); pending.erase(0, nl + 1);
                    if (!line.empty() && line.back() == '\r') line.pop_back(); if (line.empty()) continue;
                    dispatcher.push(std::move(line), [conn](const std::string& s) { conn->write(s); }, [conn] { return conn->gone.load(); });
                }
                if (pending.size() > kMaxLine) { log("[engine] a message without an end: the connection is closed"); break; }
            } } catch (...) { log("[engine] a connection ended by an error"); }
        }).detach();
    }
}
static void make_engine(Engine& e, const Args& a) {
    e.fallback = std::make_unique<AQDSFallbackStore>(widen(a.required("--fallback-aqds")), widen(a.required("--fallback-manifest")));
    std::string state; if (const char* s = a.get("--state-dir")) state = s; else {
        PWSTR home = nullptr;                                           // the profile folder in UTF-16: a user named in Chinese has one too
        state = (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Profile, 0, nullptr, &home)) ? narrow(home) : std::string(".")) + "\\.aquaduo"; CoTaskMemFree(home); }
    CreateDirectoryW(widen(state).c_str(), nullptr);                    // the user's profile is already private to them
    if (const char* p = a.get("--char-to-keys")) { try { e.char_index = std::make_unique<CharKeyIndex>(widen(p)); } catch (...) {} }
    if (!e.char_index) log("[engine] char_to_keys.json not found; the third source has no character table");
    if (e.char_index) {                                                 // the other readings: --char-readings / --char-readings-tw, or the files beside char_to_keys.json
        const std::wstring c = widen(a.get("--char-to-keys")); const size_t slash = c.find_last_of(L"\\/"); const std::wstring dir = slash == std::wstring::npos ? L"" : c.substr(0, slash + 1);
        std::wstring r = a.get("--char-readings") ? widen(a.get("--char-readings")) : dir + L"terra_pinyin.dict.yaml";
        const std::wstring tw = a.get("--char-readings-tw") ? widen(a.get("--char-readings-tw")) : dir + L"char_readings_tw.tsv";
        if (GetFileAttributesW(tw.c_str()) != INVALID_FILE_ATTRIBUTES) {
            try { e.char_index->read_taiwan(tw); } catch (const std::exception& ex) { log(std::string("[engine] Taiwan's readings not read: ") + ex.what()); }
        }
        if (GetFileAttributesW(r.c_str()) == INVALID_FILE_ATTRIBUTES) r.clear();
        const std::wstring said = a.get("--particles") ? widen(a.get("--particles")) : dir + L"particles_tw.tsv";
        if (!r.empty() || !e.char_index->taiwan.empty()) {
            try { e.char_index->add_readings(r); log("[engine] other readings: " + std::to_string(e.char_index->added) + " (Taiwan's " + std::to_string(e.char_index->taiwan_added)
                    + ", for " + std::to_string(e.char_index->taiwan_chars) + " characters; " + std::to_string(e.char_index->demoted) + " table readings Taiwan does not have sort after)");                if (!e.char_index->disagreements.empty()) { std::string l = "[engine] the character table types these syllables otherwise than the pinyin rules:";
                    for (auto& py : e.char_index->disagreements) l += " " + py; log(l); } }
            catch (const std::exception& ex) { log(std::string("[engine] other readings not read: ") + ex.what()); }
        }
        if (GetFileAttributesW(said.c_str()) != INVALID_FILE_ATTRIBUTES) {   // after the other readings: what is not among them is only said so
            try { e.char_index->read_particles(said); log("[engine] particles: " + std::to_string(e.char_index->particle_chars.size()) + ", with " + std::to_string(e.char_index->spoken.size()) + " readings only said"); }
            catch (const std::exception& ex) { log(std::string("[engine] particles not read: ") + ex.what()); }
        }
    }
    if (const char* d = a.get("--decoder-dir")) { e.decoder = DecoderSession::open(d, a.get("--metallib"));
        if (e.decoder) { if (e.installed) e.init_compute(); e.decoder->restore_tier(widen(state) + L"\\tier"); e.decoder->warm_up(); } }
    if (e.decoder) g_maintain = e.decoder->handle;
    if (const char* d = a.get("--decoder-dir")) { e.freq = std::make_unique<CharFrequency>(widen(d)); if (!e.freq->ok) e.freq.reset(); }
    if (!e.freq) log("[engine] no character frequency table; the third source falls back to code-point order");
    log(std::string("[engine] ready decoder=") + (e.decoder ? "true" : "false") + " chars=" + std::to_string(e.char_index ? e.char_index->count : 0) + " freq=" + (e.freq ? "true" : "false") + " state=" + state);
    e.memory = std::make_unique<PersonalMemoryStore>(state);
    e.shared = std::make_unique<SharedState>(widen(state));
    std::wstring words = a.get("--english-words") ? widen(a.get("--english-words")) : std::wstring();
    if (words.empty() && a.get("--char-to-keys")) { const std::wstring c = widen(a.get("--char-to-keys")); const size_t slash = c.find_last_of(L"\\/"); words = (slash == std::wstring::npos ? L"" : c.substr(0, slash + 1)) + L"english_words.txt"; }
    e.english = std::make_unique<EnglishWords>(words, widen(state));     // read at the first question
    if (e.decoder) e.english->set_syllables(e.decoder->syllable_keys);
    e.english->follow_screen = e.installed;
    log("[engine] personal memory rows=" + std::to_string(e.memory->rows().size()));
}

// The installed engine and the measurement go by the person's setting alone (windows/docs/compute-device-spec.md §3):
// AQ_SYL_GPU / AQ_SYL_GPU_EP, which an earlier switcher left in the user's environment (an app started before the
// installer cleared them still hands them on), would otherwise put the syllable model somewhere else than the settings
// app shows.  They stay for measuring with aq_check and serve-ui-jsonl.
static void ignore_gpu_environment() {
    for (const char* v : {"AQ_SYL_GPU", "AQ_SYL_GPU_EP"})
        if (const char* e = std::getenv(v); e && *e) { log(std::string("[engine] ") + v + "=" + e + " ignored: the settings choose the CPU or the GPU"); _putenv_s(v, ""); }
}

// ---- AquaDuoEngine --command measure --decoder-dir D: this machine's speed for 自動 (windows/docs/compute-device-spec.md
// §4.1-4.2).  The CPU alone, then the syllable model on the GPU when it can be used, each typing a fixed set of sentences
// a key at a time the way the engine drives the decoder (decode then maintain; reset between sentences; the accurate
// tier throughout, so both are timed on the same work), with the engine's polite settings: below-normal priority, its
// usual threads.  At a typing pace, as winbench/run_gpu_typing.sh measured it: 100-250 ms idle before each key, 2 s
// before the first key of a sentence and before every 12th key (not timed).  Back to back, an RTX 3080 beat this
// machine's 16 cores (77 against 92 ms a key); typed, it fell behind (120 against 92), because between keys its driver
// drops the clocks, and a measurement without the pauses would choose the slower one.  The first sentence warms up,
// back to back and not timed (first passes compile and allocate); then sentences until at least two are done and ~20 s
// have passed.  Per key = the median.  Written to HKCU\Software\AquaDuo\ComputeMeasure and printed as one JSON line;
// exit 0 when saved.  The settings app runs it for 「重新量測」, with the engine stopped.
namespace measure {
const char* const kWarm = "fu/31831l4el4ru4eo3ji3";                 // packaging/check/sentences.tsv's key strings
const char* const kSentences[] = {"rup wu0 wu0 fu4cp3cl3", "ji3ap7au/6wu0 vu84j3d9 cjo4", "5k4ek4jp4wu6vm ul4y94wl3xjp4",
                                  "j03g;4ul41j4ul4u fu3t z04", "w8 u3ru/ 2l4ej/ n xk7"};
struct Result { double p50 = 0, p95 = 0; size_t keys = 0; double seconds = 0; };
Result time_keys(aq_decoder* d, double budget_s) {
    using clk = std::chrono::steady_clock;
    unsigned seed = 7153; int typed = 0;
    auto type = [&](const std::string& keys, std::vector<double>* ms) {
        aq_reset(d); aq_set_tier(d, 0);
        for (size_t k = 1; k <= keys.size(); k++) {
            if (ms) {                                             // the typing pace
                seed = seed * 1103515245u + 12345u;
                const int idle = k == 1 || ++typed % 12 == 0 ? 2000 : 100 + (int)((seed >> 16) % 151);
                std::this_thread::sleep_for(std::chrono::milliseconds(idle));
            }
            const auto t = clk::now(); char* js = aq_decode(d, keys.substr(0, k).c_str(), nullptr);
            if (ms) ms->push_back(std::chrono::duration<double, std::milli>(clk::now() - t).count());
            if (js) aq_free(js);
            aq_maintain(d);
        }
    };
    type(kWarm, nullptr);
    Result r; std::vector<double> ms; const auto t0 = clk::now(); int done = 0;
    for (const char* s : kSentences) { type(s, &ms); done++; if (done >= 2 && std::chrono::duration<double>(clk::now() - t0).count() > budget_s) break; }
    aq_reset(d);
    r.seconds = std::chrono::duration<double>(clk::now() - t0).count();
    std::sort(ms.begin(), ms.end()); r.keys = ms.size();
    if (!ms.empty()) { r.p50 = ms[ms.size() / 2]; r.p95 = ms[std::min(ms.size() - 1, (size_t)(ms.size() * 0.95))]; }
    return r;
}
}  // namespace measure
static int run_measure(const Args& a) {
    ignore_gpu_environment();
    const std::string dir = a.required("--decoder-dir");
    aq_decoder* d = aq_open(dir.c_str(), nullptr);
    if (!d) { ojson f; f["ok"] = false; f["error"] = std::string("decoder unavailable: ") + aq_last_error(); std::printf("%s\n", f.dump().c_str()); log("[measure] " + f.dump()); return 1; }
    aqtip::ComputeMeasure m; m.valid = true; m.date = aqtip::today(); m.cpu_name = aqtip::cpu_name(); m.gpu_name = aqtip::gpu_names();
    const std::string isa = decoder_isa(); const bool avx2 = isa == "avx2"; m.isa = widen(isa);
    aq_set_device(d, 0);
    const measure::Result cpu = measure::time_keys(d, 20);
    m.cpu_ms = std::max(1, (int)std::lround(cpu.p50));
    measure::Result gpu; std::string gpu_device;
    if (aq_set_device(d, 2) == 2) {
        if (char* n = aq_device_name(d)) { gpu_device = n; aq_free(n); }
        gpu = measure::time_keys(d, 20); m.gpu_ms = std::max(1, (int)std::lround(gpu.p50));
    } else { const char* e = aq_last_error(); m.gpu_error = widen(e && *e ? e : "the GPU cannot be used"); }
    aq_set_device(d, 0); aq_close(d);
    const bool saved = m.save();
    const aqtip::ComputeChoice c = aqtip::decide_compute(aqtip::kComputeAuto, m, avx2, false);
    ojson out; out["ok"] = saved; out["cpu_ms"] = m.cpu_ms; out["cpu_p95_ms"] = std::lround(cpu.p95); out["cpu_keys"] = cpu.keys;
    if (m.gpu_ms > 0) { out["gpu_ms"] = m.gpu_ms; out["gpu_p95_ms"] = std::lround(gpu.p95); out["gpu_keys"] = gpu.keys; out["gpu_device"] = gpu_device; }
    else { out["gpu_ms"] = nullptr; out["gpu_error"] = narrow(m.gpu_error); }
    out["cpu"] = narrow(m.cpu_name); out["gpus"] = narrow(m.gpu_name); out["isa"] = narrow(m.isa); out["choice"] = c.gpu ? "gpu" : "cpu";
    std::printf("%s\n", out.dump().c_str()); std::fflush(stdout);
    log("[measure] " + out.dump());
    return saved ? 0 : 1;
}
// ---- AquaDuoEngine --command measure-status: the stored measurement, for the installer's 量測 page
// (windows/docs/installer-spec.md §6.4), which leaves 「現在量測」 unchecked when this user's machine was measured and
// its CPU and GPUs are still the ones it was measured on.  The GPU names are DXGI's, which the installer's script cannot
// get, so the engine says it.  One JSON line - measured, and when it is: cpu_ms, gpu_ms (0: the GPU could not be used),
// date, choice (what 自動 makes of it), hardware_changed - with setting, the 運算方式 chosen.  Nothing is loaded.
static int run_measure_status() {
    const aqtip::ComputeMeasure m = aqtip::ComputeMeasure::load();
    ojson out; out["measured"] = m.valid; out["setting"] = aqtip::Settings::load().compute_device;
    if (m.valid) {
        const aqtip::ComputeChoice c = aqtip::decide_compute(aqtip::kComputeAuto, m, m.isa == L"avx2", false);
        out["cpu_ms"] = m.cpu_ms; out["gpu_ms"] = m.gpu_ms; out["date"] = narrow(m.date); out["choice"] = c.gpu ? "gpu" : "cpu";
        out["hardware_changed"] = m.hardware_changed();
    }
    std::printf("%s\n", out.dump().c_str()); std::fflush(stdout);
    return 0;
}

// ---- AquaDuoEngine --command english-check --sentences S --english-words E: how much 英文補完 helps, over sentences of
// Chinese with English in them (packaging/check/english_sentences.txt), typed a letter at a time by someone who takes the
// suggestion as soon as it is the word meant.  A word costs its letters, or the letters typed until then and the Tab (Shift
// is not counted, nor reading the suggestion).  Twice: with the common words only (nothing learned yet), and with every
// word of the sentences typed twice before.  shown: how many of the suggestions that came up were the word meant, counted
// once per suggestion and word - a suggestion that stays up over several letters is one.  One JSON line for each, and the
// time a lookup takes.  --text T instead of --sentences S: 英文模式也補 over English text (README.en.md), the words
// followed by a space taken with Space, the rest with → (keys count the letters and the key after a word).  left_up: the words after whose last letter a suggestion shows, all of them wrong by then (what a
// key that both takes one and does something else would get wrong).  Nothing is read from or written to the person's own words.
static int run_typing_check(const Args& a, const std::string& t) {
    auto letter = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); };
    wchar_t tmp[MAX_PATH]; GetTempPathW(MAX_PATH, tmp); const std::wstring dir = std::wstring(tmp) + L"aq-english-check-" + std::to_wstring(GetCurrentProcessId()); CreateDirectoryW(dir.c_str(), nullptr);
    {   EnglishWords english(widen(a.required("--english-words")), dir); size_t words = 0, keys = 0, tab = 0, space = 0, shown = 0, right = 0, left_up = 0; ojson wrong = ojson::array();
        for (size_t at = 0; at < t.size();) {
            if (!letter(t[at])) { at++; continue; }
            size_t e = at; while (e < t.size() && letter(t[e])) e++;
            const std::string w = t.substr(at, e - at); const bool spaced = e >= t.size() || t[e] == ' ' || t[e] == '\n' || t[e] == '\r'; at = e;
            size_t with_tab = w.size() + 1, with_space = w.size() + 1; std::string last; words++; keys += w.size() + 1;
            for (size_t n = 1; n < w.size(); n++) { const std::string s = english.complete(w.substr(0, n), true); if (!s.empty() && s != last) { shown++; right += s == w; } last = s;
                if (s == w) { with_tab = std::min(with_tab, n + 2); with_space = std::min(with_space, spaced ? n + 1 : n + 2); break; } }
            tab += with_tab; space += with_space;
            if (const std::string s = english.complete(w, true); !s.empty() && spaced) { left_up++; if (wrong.size() < 20) wrong.push_back(w + " " + s); }
            english.learn({w}, 1, true);
        }
        ojson out; out["words"] = words; out["keys"] = keys; out["saved_tab_percent"] = std::lround(1000.0 * (keys - tab) / std::max<size_t>(1, keys)) / 10.0; out["saved_space_percent"] = std::lround(1000.0 * (keys - space) / std::max<size_t>(1, keys)) / 10.0;
        out["shown"] = shown; out["shown_right"] = right; out["left_up"] = left_up; out["left_up_words"] = wrong; std::printf("%s\n", out.dump().c_str()); }
    DeleteFileW((dir + L"\\english_words.tsv").c_str()); RemoveDirectoryW(dir.c_str()); std::fflush(stdout); return 0;
}
static int run_english_check(const Args& a) {
    std::vector<std::string> sentences;
    if (const char* text = a.get("--text")) return run_typing_check(a, read_file(widen(text)));
    { const std::string t = read_file(widen(a.required("--sentences"))); for (size_t at = 0; at < t.size();) { size_t e = t.find('\n', at); if (e == std::string::npos) e = t.size(); std::string l = t.substr(at, e - at); at = e + 1; if (!l.empty() && l[0] != '#') sentences.push_back(l); } }
    auto part = [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-' || c == '.' || c == '\'' || c == '@' || c == '_'; };
    std::vector<std::string> words;
    for (auto& s : sentences) for (size_t i = 0; i < s.size();) { if (!part(s[i])) { i++; continue; } size_t e = i; while (e < s.size() && part(s[e])) e++; words.push_back(s.substr(i, e - i)); i = e; }
    wchar_t tmp[MAX_PATH]; GetTempPathW(MAX_PATH, tmp); const std::wstring dir = std::wstring(tmp) + L"aq-english-check-" + std::to_wstring(GetCurrentProcessId());
    CreateDirectoryW(dir.c_str(), nullptr);
    for (const bool learned : {false, true}) {
        EnglishWords english(widen(a.required("--english-words")), dir); english.listed();
        if (learned) for (int i = 0; i < 2; i++) english.learn(words, 1);
        size_t letters = 0, keys = 0, taken = 0, shown = 0, right = 0, left_up = 0, lookups = 0; double us = 0, worst = 0;
        for (const std::string& w : words) {
            letters += w.size(); size_t cost = w.size(); std::string last;
            for (size_t n = 1; n <= w.size(); n++) {
                const auto t = std::chrono::steady_clock::now(); const std::string s = english.complete(w.substr(0, n));
                const double d = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t).count(); us += d; worst = std::max(worst, d); lookups++;
                if (!s.empty() && s != last) { shown++; right += s == w; }
                last = s; if (s == w) { cost = n + 1; taken++; break; }
            }
            keys += cost; left_up += !english.complete(w).empty();
        }
        ojson out; out["learned"] = learned; out["sentences"] = sentences.size(); out["words"] = words.size(); out["letters"] = letters; out["keys"] = keys;
        out["saved_percent"] = std::lround(1000.0 * (letters - keys) / std::max<size_t>(1, letters)) / 10.0; out["words_completed"] = taken;
        out["shown"] = shown; out["shown_right"] = right; out["left_up"] = left_up; out["lookup_us"] = std::lround(us / std::max<size_t>(1, lookups) * 10) / 10.0; out["lookup_worst_us"] = std::lround(worst * 10) / 10.0;
        std::printf("%s\n", out.dump().c_str());
    }
    DeleteFileW((dir + L"\\english_words.tsv").c_str()); RemoveDirectoryW(dir.c_str()); std::fflush(stdout);
    return 0;
}

static int run(int argc, char** argv) {
    Args a(argc, argv);
    if (a.flags.count("--version")) { std::printf("AquaDuoEngine %s\n", aq_version()); return 0; }
    if (const char* p = a.get("--check-char-coverage")) { CharKeyIndex idx(widen(p)); auto gaps = idx.coverage_gaps();
        std::printf("{\"chars\":%zu,\"missing\":%zu,\"ok\":%s}\n", idx.count, gaps.size(), gaps.empty() ? "true" : "false"); return gaps.empty() ? 0 : 1; }
    // The pipe engine is the installed one: the person's settings (AquaDuoSettings.exe) choose the pronunciation pairs and
    // the dictionary weight, unless the environment already does (evaluation runs).
    // Below normal (windows/docs/compute-device-spec.md §5.2): a game or whatever else the person is doing gets the CPU
    // first, and a busy machine shows the candidates a little later.  The Mac's engine runs at user-interactive QoS, but
    // there the heavy work is on the GPU; here the character model, at least, is on the CPU.  Set before the model loads.
    SetPriorityClass(GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS);
    if (a.get("--command") && std::string(a.get("--command")) == "measure") return run_measure(a);
    if (a.get("--command") && std::string(a.get("--command")) == "measure-status") return run_measure_status();
    if (a.get("--command") && std::string(a.get("--command")) == "english-check") return run_english_check(a);
    const bool command_is_pipe = a.get("--command") && std::string(a.get("--command")) == "serve-pipe";
    // The installed engine: the per-user pipe that every app's text service talks to (no --pipe), or --installed (to test
    // it).  It alone follows the machine: 運算方式, the battery, a full-screen program.
    const bool installed = command_is_pipe && (!a.get("--pipe") || a.flags.count("--installed"));
    if (installed) ignore_gpu_environment();
    if (command_is_pipe) {
        // One engine per pipe, decided before the model is loaded: the engine started at logon and one an app starts
        // for its first key (or two apps') can overlap, and each used to load the model (seconds, ~200 MB, on a cold
        // disk after a reboot) only to find the pipe taken.  The claim is held for the life of the process.
        const std::wstring pipe = a.get("--pipe") ? widen(a.get("--pipe")) : aqtip::engine_pipe_name();
        if (pipe.empty()) { log("[engine] this user's SID cannot be read: no pipe"); return 1; }
        const std::wstring claim = L"Local\\" + pipe.substr(pipe.find_last_of(L'\\') + 1);
        const HANDLE held = CreateMutexW(nullptr, FALSE, claim.c_str());
        if ((held && GetLastError() == ERROR_ALREADY_EXISTS) || (!held && GetLastError() == ERROR_ACCESS_DENIED)) {   // denied: an elevated engine holds it
            log("[engine] another engine already serves or is starting for " + narrow(pipe)); return 0;
        }
        const aqtip::Settings s = aqtip::Settings::load();
        if (!std::getenv("AQ_FUZZY")) _putenv_s("AQ_FUZZY", s.fuzzy_pairs().c_str());
        if (!std::getenv("AQ_LEXICON_WEIGHT")) _putenv_s("AQ_LEXICON_WEIGHT", s.lexicon_priority ? "4" : "0");
    }
    Engine engine; engine.installed = installed;
    make_engine(engine, a);
    if (a.flags.count("--selftest")) { contract::Request r; r.client_id = "selftest"; r.generation = 1; r.raw_keys = a.get("--raw") ? a.get("--raw") : "ji3"; r.raw_identity = contract::identity(r.raw_keys);
        r.context_identity = contract::context_identity(""); r.max_candidates = 9; emit(engine.respond(r)); return 0; }
    const std::string command = a.get("--command") ? a.get("--command") : "serve-ui-jsonl";
    if (command != "serve-ui-jsonl" && command != "serve-pipe") throw contract::invalid("unknown --command");
    if (command == "serve-pipe") return serve_pipe(engine, a.get("--pipe") ? widen(a.get("--pipe")) : aqtip::engine_pipe_name());
    // serve-ui-jsonl: lines on stdin, answers on stdout, through the same dispatcher as the pipe
    Dispatcher dispatcher(engine); std::thread worker([&] { dispatcher.run(); });
    std::string line;
    while (std::getline(std::cin, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        // (a shared-state answer is written from this thread, the others from the worker's: one at a time)
        dispatcher.push(std::move(line), [](const std::string& s) { static std::mutex out; std::lock_guard<std::mutex> g(out); std::fwrite(s.data(), 1, s.size(), stdout); std::fflush(stdout); });
    }
    dispatcher.stop(); worker.join();
    return 0;
}

// wmain: the arguments come in UTF-16 and are kept in UTF-8, as every path in here is (main would hand over the ANSI code
// page's, and a folder named in Chinese would come out wrong).
int wmain(int argc, wchar_t** wargv) {
    std::vector<std::string> args; for (int i = 0; i < argc; i++) args.push_back(narrow(wargv[i]));
    std::vector<char*> pointers; for (std::string& s : args) pointers.push_back(&s[0]); pointers.push_back(nullptr);
    char** argv = pointers.data();
    _setmode(_fileno(stdin), _O_BINARY); _setmode(_fileno(stdout), _O_BINARY);
    // --log FILE: stderr to a file, for an engine started without a console (the text service starts it detached)
    // The decoder's own messages ([aq] ..., such as which GPU it runs on) come from its DLL's C runtime, which takes the
    // process's stderr handle when it loads (after this): it is pointed at the file too, or they would be lost.
    // _wfreopen, not _wfreopen_s: a file _wfreopen_s opens for writing no one else can open while the engine runs, not
    // even to read it; this one others can read (or follow) meanwhile, as on the Mac.
    for (int i = 1; i + 1 < argc; i++) if (std::string(argv[i]) == "--log") {
        if (_wfreopen(widen(argv[i + 1]).c_str(), L"a", stderr)) { std::setvbuf(stderr, nullptr, _IONBF, 0); SetStdHandle(STD_ERROR_HANDLE, (HANDLE)_get_osfhandle(_fileno(stderr))); } }
    try { return run(argc, argv); } catch (const std::exception& e) { log(std::string("AquaDuoEngine failed: ") + e.what()); return 1; }
}
