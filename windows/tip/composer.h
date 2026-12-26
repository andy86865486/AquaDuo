// The composition state machine of the Windows text service: what third_party/squirrel/sources/SquirrelInputController.swift
// does on the Mac, without TSF - keys in, effects out (preedit, commits, the candidate panel, engine requests).  The
// text service drives it from its key event sink and draws what it asks for; tests drive it with a fake host.
//
// Differences from the Mac shell, all deliberate:
//   - A key that ends the composition while the engine's answer is still pending waits for that answer in place (up to
//     the reply timeout) instead of being queued and replayed later.  Same result for the person typing, much less state.
//   - When the engine is unavailable there is no librime to convert with: the composition is committed as bopomofo.
#pragma once
#include <algorithm>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>
#include "settings.h"

namespace aqtip {

struct Key {
    uint32_t vk = 0;                 // virtual-key code
    bool shift = false, ctrl = false, alt = false, caps = false;
    bool win = false;                // a Windows key is held
    uint32_t time = 0;               // when it was pressed (GetMessageTime / GetTickCount); 0: unknown
};

struct Candidate {
    std::string text;                // UTF-8, as the engine sent it
    std::wstring wtext;
    std::vector<std::string> provenance;
    std::optional<int> consumed;     // keys it accounts for; nullopt = all of them
    int group = 0;                   // 0 sentences, 1 words, 2 characters, 3 the bopomofo itself
    bool memory = false;             // shown with the 「記憶」 note
    bool forgotten = false;          // right-clicked: no longer remembered; grey, with 「已刪除」, still there to be picked (and remembered again)
    std::string forget_id;           // the forget sent for it, which another right click undoes
    bool forget_pending = false;     // ... not answered yet: nothing shows until the engine has done it
    bool english = false;            // 中英混打: the letters at the end of the keys as English (the Chinese before them stays as it was)
};

struct PanelView {                   // what the candidate window shows
    std::vector<int> rows;           // indices into the candidate list, this page
    int highlighted = -1;            // index into the candidate list
    const std::vector<Candidate>* cands = nullptr;
    bool interim = false;            // an answer for fewer keys than typed
    bool suggestion = false;         // 英文補完: one word, taken with Tab or → (no number, nothing highlighted)
    const wchar_t* key = L"Tab";     // ... the key named beside it
};

// What the text service does for the composer.  Called synchronously, inside the key's edit session.
class Host {
public:
    virtual ~Host() = default;
    // start or update the composition; empty ends it with nothing inserted.  caret: where the caret goes inside it, in
    // UTF-16 units from its start; -1 at the end.  mark_from, mark_len: a part shown as the one in focus (a punctuation
    // whose list is open), in the same units; mark_len 0 for none
    virtual void set_preedit(const std::wstring& text, int caret = -1, int mark_from = -1, int mark_len = 0) = 0;
    virtual void commit(const std::wstring& text) = 0;           // insert text in place of the composition, ending it
    virtual void beep() = 0;
    virtual std::string context_before_caret() = 0;             // up to 256 UTF-16 units before the insertion point, UTF-8; "" when unknown
    virtual bool secure_input() = 0;                             // a password field, or one whose app wants nothing kept of it: nothing is remembered
    virtual bool secret_input() { return secure_input(); }       // a password field: nothing is suggested either
    // Whether every character of a candidate has a font to draw it (else it shows as a box): AquaType leaves out the
    // ones that would not show.
    virtual bool drawable(const std::wstring&) { return true; }
    // 記住上次選的標點: the symbol last picked from a punctuation's list for a key ("" for none), and keeping a new one.
    // Asked for while a key is handled, so from what the host already has: the engine keeps them for every app (the
    // composer sends it each new one, share_punctuation) and they reach the host with its answers (shared_punctuation).
    virtual std::wstring punctuation_memory(const std::string& /*key*/) { return {}; }
    virtual void remember_punctuation(const std::string& /*key*/, const std::wstring& /*symbol*/) {}
    virtual void shared_punctuation(const std::map<std::string, std::wstring>& /*by_key*/) {}   // all of the engine's, as it answered
};

// A part of the composition (spec §3): a clause (bopomofo keys and the Chinese picked for them), or a separator: a
// punctuation mark or English.  The clause in focus keeps its live state in the Composer (raw_, cands_ ...); its
// entry here is filled in when it loses the focus.
struct Seg {
    enum Kind { Clause, Punct, English } kind = Clause;
    uint64_t id = 0;                                              // stays the same while others come and go
    std::wstring text;                                            // what it shows while not in focus: the clause's Chinese, the symbol, the letters
    // a clause
    std::string raw;                                              // the keys not fixed yet
    std::vector<std::pair<std::string, std::string>> pieces;      // (text, keys) fixed by Enter on a part of it, in order
    std::wstring chosen;                                          // the candidate picked for raw (text = the pieces' text + chosen)
    bool han = false;                                             // chosen came from the engine (learned at commit), not the bopomofo
    std::vector<Candidate> cands; std::string cands_raw, cands_ctx;   // its last answer, and the text before it that answer was for
    // a punctuation mark
    std::string key;                                              // the key that typed it (記住上次選的標點); "" for one not remembered
    std::wstring typed, deflt;                                    // what the key typed (first in its list), and the key's own symbol
    bool picked = false;                                          // changed from its list
};

// The engine connection, as the composer needs it.
class EngineLink {
public:
    virtual ~EngineLink() = default;
    virtual bool send(const std::string& line) = 0;             // false when there is no engine
    // For what a key must not wait for (英文模式也補): goes now or not at all, and an engine that is not running is not started
    virtual bool send_now(const std::string& line) { return send(line); }
    virtual bool next_line(std::string* line, uint32_t wait_ms) = 0;   // the next reply line, waiting at most wait_ms
    virtual bool came_up() { return false; }                    // once, after an engine that was not there has appeared
    virtual bool lost() { return false; }                       // the connection has ended, and no line from it is left to read
};

enum class Result { Eaten, Pass };

class Composer {
public:
    Composer(Host& host, EngineLink& engine);
    void set_settings(const Settings& s) { settings_ = s; if (!composing()) sentence_latched_ = s.sentence_preedit; }
    const Settings& settings() const { return settings_; }
    // Would key() eat this key?  No side effects (OnTestKeyDown).
    bool wants(const Key& k) const;
    Result key(const Key& k);
    // PrtSc and the Windows key, and whatever is pressed while a Windows key is held (Win+Shift+S): Windows' own, pictures of the
    // screen among them.  They go by, and what is being typed stays as it is.
    static bool for_windows(const Key& k);
    // Shift alone: down then up with nothing in between, under 0.5 s.  The text service tracks the tap and calls this.
    void shift_tapped();
    void note_other_key() {}
    // Replies that arrived while nothing was waiting for them; returns true when the panel changed.  An engine that has
    // just come up is asked for the keys typed while it was starting.
    bool pump();
    // A click on a candidate row.
    void select(int index);
    void page(bool down);
    // A right click on a candidate row (windows/docs/personal-memory-manager-spec.md §8): a 「記憶」 one is forgotten at once,
    // one forgotten is remembered again as it was; nothing for the others.  The row changes when the engine says it is done.
    void toggle_memory(int index);
    // How many full-width characters a line of the candidate window holds: a page has nine lines, and a long candidate
    // takes as many as it wraps to (the window works it out from the screen, as the Mac panel does).
    void set_line_chars(int n) { line_chars_ = std::max(8, n); }
    // Focus left the field or the input method was switched away: commit what is there.
    void focus_lost();

    bool composing() const { return !raw_.empty() || !segs_.empty(); }
    bool ascii_mode() const { return ascii_global_ || ascii_session_; }
    bool ascii_global() const { return ascii_global_; }            // the lasting mode, without what holds for this field only
    void reset_session_mode() { ascii_session_ = false; }
    void set_ascii(bool ascii) { ascii_global_ = ascii; ascii_session_ = false; }   // the mode chosen from outside (the taskbar indicator)

    // State every app shares, kept by the engine (windows/docs/input-mode-memory.md): 中/英 when 中英模式記憶 is
    // 「全部程式共用」, and the remembered punctuation.  Nothing here waits for the engine: a question goes out, and its
    // answer is read with the others (pump) whenever it comes; a key meanwhile goes by what the app already has.
    // Off (the default) for a host that must not reach the engine for this: the secure desktop, an AppContainer app.
    void set_sharing(bool on) { sharing_ = on; }
    void ask_shared_state();                                         // on activation and focus, and when the engine comes up
    void share_ascii(bool ascii);                                    // the lasting 中/英 chosen here: for every app
    // The engine's 中/英 from its latest answer, once: 1 英, 0 中, -1 it has none yet (started since).  Not when the mode
    // was chosen here after the question went out: the answer is older than that choice.
    std::optional<int> take_shared_ascii() { auto a = shared_ascii_; shared_ascii_.reset(); return a; }
    // The engine's latest answer for the English typed straight into the app (EnglishTyping), once: (its seq, the word)
    std::optional<std::pair<uint64_t, std::wstring>> take_typed() { auto a = std::move(typed_answer_); typed_answer_.reset(); return a; }
    PanelView panel() const;
    const std::string& panel_raw() const { return panel_raw_; }   // the keys the shown candidates answer
    bool panel_visible() const {
        return composing() && (sentence_mode() ? choosing_ : on_punct() ? !punct_cands_.empty() : (!raw_.empty() && !letters_shown()) || suggesting());
    }
    // 中英混打 (spec §9.3): the keys since the last tone are an English word (or four letters or more that begin one) and
    // show as letters, those of a syllable after it as bopomofo.  Only letters that no syllable has, so Chinese typed right
    // never does.  What shows is what Enter sends.
    bool letters_shown() const { return shown_letters() > 0; }
    size_t shown_letters() const;                                    // how many of the keys since the last tone
    // An answer changed whether they do while no key was being handled: the composition has to be shown again
    bool preedit_stale() const { return composing() && !sentence_mode() && on_clause() && mixed() && !raw_.empty() && clause_text() != drawn_; }
    // 英文補完 (spec §9.1): a word is suggested for the English being typed in the composition.  It is only ever in the
    // panel, never in the composition; Tab, → (at the end) or a click takes it.
    bool suggesting() const { return !suggestion_.empty(); }
    // The panel's place is wanted: it shows, or a suggestion for the word being typed may come (outside any edit session)
    bool panel_place_wanted() const { return panel_visible() || (composing() && !asked_.empty()); }
    // Where the word at the end of English text begins (its size for none), and the words in it that can be learned:
    // letters, digits and . - _ ' @ inside a word, so an address or Node.js is one.
    static size_t word_start(const std::wstring& text);
    static std::vector<std::string> english_words(const std::wstring& text);
    // The composition is clauses and separators (spec §3); only the clause in focus is shown as bopomofo.  The parts,
    // for tests: the one in focus, -1 for none.
    const std::vector<Seg>& parts() const { return segs_; }
    int focus() const { return focus_; }
    const std::string& raw_for_test() const { return raw_; }
    bool on_empty_clause_for_test() const { return on_empty_clause(); }
    bool on_punct() const { return !sentence_mode() && focus_ >= 0 && focus_ < (int)segs_.size() && segs_[focus_].kind == Seg::Punct; }
    // 打標點時自動送出: the punctuation that ends a sentence and sends the composition (，。？！；‧ and , . ? ! ;)
    static bool sentence_end(const std::wstring& sym);
    // A punctuation mark's list (spec §4.1): what the key typed first, the key's own symbol second, then the rest of its
    // kind, the vertical forms last
    static std::vector<std::wstring> punctuation_choices(const std::wstring& typed, const std::wstring& deflt);
    static constexpr int kMaxChars = 500;                          // the whole composition (spec §3)
    // 整句直出 (the default): the composition shows the sentence itself, as Microsoft Bopomofo does; ← → move inside it
    // and ↓ opens the candidates for the character at the caret.  Off: the bopomofo is shown and picked from the panel.
    // (a change of this setting waits for the composition in progress to end)
    bool sentence_mode() const { return composing() ? sentence_latched_ : settings_.sentence_preedit; }
    // 標點符號習慣 Windows (Microsoft Bopomofo's keys); 整句直出 keeps the Mac's (spec §6)
    bool windows_punctuation() const { return settings_.punctuation_style == 1 && !sentence_mode(); }
    // Microsoft Bopomofo's Ctrl punctuation (Ctrl+' → 、, Ctrl+[ → 【, Ctrl+Shift+1 → ！ ...); nullptr for a key that has none
    static const wchar_t* windows_ctrl_symbol(const Key& k);
    // Ctrl keys Microsoft Bopomofo swallows while composing, the composition staying (Ctrl+`, Ctrl+/, most Ctrl+Shift+symbols)
    static bool windows_ctrl_swallowed(const Key& k);
    // What the candidates are for, in UTF-16 units from the composition's start (the panel lines up with it): 整句直出's
    // character at the caret; otherwise the clause or punctuation in focus.
    bool target_span(int* offset, int* length) const;
    // Shows the composition again (an answer arrived while no key was being handled).
    void refresh_preedit();

    static std::wstring echo(const std::string& raw);              // the bopomofo shown inline
    static std::wstring bopomofo_text(const std::string& raw);     // the bopomofo as text: no spaces, no first-tone mark
    static bool is_raw_key(char c);
    static char key_char(uint32_t vk);                              // the US-layout character of a key, 0 for none
    static char numpad_char(uint32_t vk);                           // a numeric keypad key's digit or + - * / ., 0 for none
    static int numpad_digit(uint32_t vk);                           // the numeric keypad's 1-9, 0 for any other key (its 0 too)

private:
    Result key_inner(const Key& k);
    void begin_seq();
    void set_raw(const std::string& raw, bool preserve_panel = false);
    void request(const std::string& raw);
    void send_request(const std::string& raw);
    void handle_line(const std::string& line);             // never throws: an answer that cannot be read is as none
    void take_line(const std::string& line);
    bool waiting_for_current() const;
    void wait_for_answer(uint32_t ms);
    uint32_t reply_timeout_ms(size_t keys) const { return 1500 + 20 * (uint32_t)keys; }
    // A key that commits waits longer: the person asked for the text, and the only thing left without an answer is the
    // bopomofo itself (there is no librime conversion to fall back on here).  A busy machine can take seconds.
    uint32_t commit_wait_ms(size_t keys) const { return 5000 + 20 * (uint32_t)keys; }

    bool commit_highlighted();                                       // Return / click: partial commits allowed
    void commit_whole(bool remember = true);                         // punctuation, Shift, focus loss: the whole input
    void commit_text(const std::wstring& text, const std::string& keys, bool remember);
    void commit_bopomofo();
    void record(const std::string& keys, const std::string& text);
    void memory_changed(const std::string& id, bool forget, bool done);   // the engine's answer to toggle_memory
    void clear_composition();
    void backspace();
    void move(int to);
    std::vector<std::vector<int>> pages() const { return pages_of(shown_list()); }
    std::vector<std::vector<int>> pages_of(const std::vector<Candidate>& list) const;
    int page_of(int index) const;
    // The n-th candidate (from 1) on the page shown, which digits pick - the panel numbers the whole list, so on the
    // second page 1 picks the one shown as 10; -1 when that page has no n-th row or what is shown cannot be picked (an
    // answer for fewer keys than typed, or none yet).
    int page_row(int n) const;
    // 整句直出
    static std::vector<std::string> segments(const std::string& raw);   // each syllable's keys, its tone key last; the last may be unfinished
    const Candidate* best_whole() const;                                 // the sentence shown: the best one that keeps the characters picked
    std::vector<std::wstring> slots() const;                             // the composition, one entry per character (a pick may be bopomofo)
    int chinese_slots() const;                                           // how many leading slots the engine's answer accounts for
    std::wstring sentence() const;
    int target() const;
    void open_pick();
    void pick(int index);
    void close_pick() { choosing_ = false; pick_.clear(); pick_hi_ = 0; }
    void delete_before_caret();
    Result sentence_key(const Key& k, char c, bool* handled);
    void handle_pick_line(const std::string& line);
    Result punctuation(const Key& k, char c);
    Result type_punctuation(const std::wstring& sym, const std::string& key = {});
    // clauses and separators (everything but 整句直出)
    Result clause_key(const Key& k);
    std::string clause_context() const;                              // the document before the composition, then the parts before the clause in focus
    bool on_clause() const { return !sentence_mode() && focus_ >= 0 && focus_ < (int)segs_.size() && segs_[focus_].kind == Seg::Clause; }
    bool on_empty_clause() const { return on_clause() && raw_.empty() && pieces_.empty(); }
    int index_of(uint64_t id) const;
    Seg new_seg(Seg::Kind kind);
    void start_clause();                                             // the composition begins with a clause in focus
    void leave_focus();                                              // the clause in focus becomes its Chinese; an empty one goes away
    void enter(int i);                                               // the part at i takes the focus (a clause shows its bopomofo again)
    void focus_on(uint64_t id) { leave_focus(); const int i = index_of(id); if (i >= 0) enter(i); }
    void drop_clause_state();
    void reset_all();
    void insert_part(Seg s);                                         // after the part in focus; an empty clause after it takes the focus
    void type_english(wchar_t ch);
    void open_punct_list();
    void replace_punct(int to);
    void clause_backspace();
    void clause_delete();
    void remove_punct(bool forward);
    void empty_clause_settles();                                     // the empty clause in focus after what was before it went
    std::vector<int> stops() const;                                  // where ← → stop, in order (see composer.cpp)
    int position() const;                                            // the focus, as one of those positions
    void go_to(int pos);
    void move_cell(int dir);                                         // ← →
    // 英文補完
    bool at_english_end() const;                                     // the focus is right after English that is being typed
    void update_suggestion();                                        // after each key: asks for the word being typed, when it changed
    void drop_suggestion() { if (suggesting()) panel_version_++; suggestion_.clear(); }
    void close_suggestion();                                         // Esc, 中/英: none for this word any more
    void take_suggestion();
    // 中英混打
    struct Run { size_t from = 0; std::string keys; std::wstring stem; std::string typed() const; bool letters() const; };   // the keys since the last tone; stem: capitals (Shift) typed right before them
    struct MixedAnswer { std::wstring word; enum Kind { None, Begins, Offer, Word, Split } kind = None; size_t length = 0; bool free = false; };   // as the engine's EnglishWords::MixedAnswer
    bool mixed() const { return settings_.mixed_typing && !sentence_mode() && !host_.secret_input(); }
    Run run_of(const std::string& raw) const;
    const MixedAnswer* mixed_answer(const Run& r) const { auto it = mixed_.find(r.typed()); return it == mixed_.end() ? nullptr : &it->second; }
    std::wstring clause_text() const;                                // the clause in focus as it shows
    void ask_mixed();                                                // after each key: what the letters are as English
    const MixedAnswer* wait_mixed(const Run& r);                     // for Space, when the answer has not come yet
    void to_english(const Run& r, const std::wstring& text, bool space = false);         // the clause in focus ends before the letters; English follows, then the next keys
    void split_letters(const Run& r, const MixedAnswer& a);          // a word and then a syllable's keys: the keys go to a clause after the English
    void settle_letters();                                           // the letters shown become English as they are (a key that ends them)
    bool back_to_chinese();                                          // ↓ right after: the keys are Chinese again
    int whole_pick() const;                                          // the candidate the clause in focus commits as: the highlighted one if it covers every key
    int total_chars() const;
    void commit_all(bool remember);
    void commit_parts(int n, bool remember);                         // the first n parts; the rest stay
    void fix_piece();                                                // Enter on a candidate for the first keys only
    const std::vector<Candidate>& shown_list() const { return sentence_mode() ? pick_ : on_punct() ? punct_cands_ : cands_; }

    Host& host_; EngineLink& engine_;
    Settings settings_;
    std::string client_id_;
    std::string raw_; uint64_t seq_ = 0;
    std::string context_; uint64_t context_seq_ = 0;
    // the panel
    std::string panel_raw_; std::vector<Candidate> cands_; int highlighted_ = 0; uint64_t published_seq_ = 0;
    // the request in flight and the one queued behind it
    std::string question_;                                 // the last one sent, for a connection lost before its answer
    bool in_flight_ = false; std::string in_flight_raw_; uint64_t in_flight_seq_ = 0; uint64_t in_flight_at_ = 0;
    std::optional<std::string> queued_raw_;
    bool engine_unavailable_ = false; int retries_ = 0; std::string retry_raw_;
    uint64_t waited_seq_ = 0;
    uint32_t waited_from_ = 0, waited_to_ = 0;   // the last wait for an answer before a commit (GetTickCount)
    bool pressed_while_waiting(const Key& k) const { return k.time && waited_to_ && k.time - waited_from_ <= waited_to_ - waited_from_; }
    std::vector<std::pair<std::string, std::string>> pieces_;          // (text, keys) committed in parts
    bool ascii_global_ = false, ascii_session_ = false;
    bool sharing_ = false, asking_ascii_ = false; std::optional<int> shared_ascii_;
    std::optional<std::pair<uint64_t, std::wstring>> typed_answer_;
    void share_punctuation(const std::string& key, const std::wstring& sym);
    bool single_quote_open_ = false, double_quote_open_ = false;
    // 整句直出: the caret (in characters, -1 = at the end), the characters picked by hand (by position), the list open
    int caret_ = -1; std::map<int, std::wstring> locks_;
    int line_chars_ = 20;
    bool choosing_ = false; std::vector<Candidate> pick_; int pick_hi_ = 0, pick_k_ = 0, pick_engine_from_ = 0; uint64_t pick_gen_ = 0;
    std::string pick_client_id_; std::wstring pick_bopomofo_;
    uint64_t panel_version_ = 0;
    // clauses and separators: the parts in order, the one in focus (-1: none, only in passing), a punctuation's list
    std::vector<Seg> segs_; int focus_ = -1; uint64_t next_id_ = 1;
    std::vector<Candidate> punct_cands_; int punct_hi_ = 0;
    std::wstring rehighlight_;                                       // a clause's earlier pick, highlighted again when its candidates come
    uint64_t clause_floor_ = 0;                                      // answers from before the clause in focus changed are not for it
    // 英文補完: the word suggested (one row for the panel), what was last asked about, the word it was closed for
    std::vector<Candidate> suggestion_; mutable bool suggestion_shown_ = false;   // shown: the panel was given it
    std::wstring asked_; uint64_t ask_seq_ = 0;
    uint64_t asked_part_ = 0, closed_part_ = 0; size_t asked_at_ = 0, closed_at_ = 0;
    // 中英混打: what the engine said of the letters typed in this composition; the last keys made English (↓ undoes it); the
    // letters ↓ chose to read as Chinese; the answer for the keys up to the last tone, kept for when what follows is English
    std::map<std::string, MixedAnswer> mixed_; bool mixed_news_ = false; std::wstring drawn_;   // drawn_: the clause in focus as last shown
    struct { uint64_t part = 0, before = 0; size_t at = 0, end = 0, from = 0; std::string raw; std::wstring stem; } undo_;
    std::optional<size_t> chinese_from_;
    std::string whole_raw_, whole_ctx_; std::vector<Candidate> whole_cands_;
    bool sentence_latched_ = false;                                  // 整句直出 as it was when the composition began
};

}  // namespace aqtip
