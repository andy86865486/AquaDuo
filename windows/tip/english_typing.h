// 英文模式也補 (windows/docs/punctuation-composition-spec.md §9.2): the word suggested while English is typed straight into
// an app in 英 mode, without TSF - keys and the document's text in, what to put into the document out.  The text service
// (tsf/typing.cpp) reads the document and draws; tests drive this with a document of their own.
//
// The letters go to the app, never through here, so what is being typed is read from the document once the app says it has
// changed: Backspace, a paste, a click elsewhere, undo need no rules of their own, and a game's keys, which change no
// text, cost nothing.  A suggestion is good for exactly the text it was asked for: from the next key until the document
// has been read again no key takes it.
//
// Nothing here waits: one question to the engine at a time, sent only if it can go at once, and an engine that is not
// running is not started.
#pragma once
#include <optional>
#include <string>
#include <vector>
#include "composer.h"

namespace aqtip {

// What is around the caret, as the document has it now.
struct CaretText {
    bool readable = false;           // false: the app does not tell, or a field that is left alone (a password, an address bar)
    bool selected = false;           // something is selected
    bool line_empty = false;         // nothing but spaces after the caret on its line
    bool keep = true;                // false: suggestions, but nothing typed here is learned (a private window)
    std::wstring before;             // up to 65 UTF-16 units before the caret
};

class EnglishTyping {
public:
    enum class Take { None, Word, WordAndSpace, Close };
    struct Insert { size_t erase = 0; std::wstring text; };          // units before the caret to take away, and what goes in
    static constexpr const char* client = "typing";                  // the engine's answers for this come with that name (Composer::take_typed)
    static constexpr size_t max_before = 65;
    static constexpr uint32_t seen_ms = 300;                         // Space takes a word shown at least this long
    static constexpr uint32_t answer_ms = 2000;                      // an answer later than that does not come any more

    explicit EnglishTyping(EngineLink& engine) : engine_(engine) {}
    // accept: Settings::english_accept.  can_replace: the app lets the letters before the caret be replaced (iph -> iPhone);
    // otherwise only words that go on from the letters as they were typed.
    void set_accept(int accept) { accept_ = accept; }
    void set_can_replace(bool can) { can_replace_ = can; }

    // What this key does to the suggestion shown; None: it is the app's.  No side effects.
    Take takes(const Key& k, bool repeat) const;
    // A key that goes to the app, before the app has it.
    void passed(const Key& k);
    // The document changed: is it worth reading, and what it says.  changed() returns whether a word is being typed there
    // that something may be suggested for (its place on the screen will be wanted).
    bool wants_text() const { return expect_ != Nothing || !word_.empty() || !typed_.empty(); }
    bool changed(const CaretText& t);
    // Letters were typed and the document has said nothing since: the app did not take them
    void nothing_changed() { if (expect_ != Nothing) { expect_ = Nothing; hide(); } }
    bool waiting_for_text() const { return expect_ != Nothing; }
    // The engine's answer.  Returns whether what is suggested changed.
    bool answer(uint64_t seq, const std::wstring& word);
    // The word is taken: what to put in, if the document is still as it was.  Nothing: the key is the app's after all.
    std::optional<Insert> take(Take how, const CaretText& now);
    void close();                                                    // Esc: none for this word any more
    void leave();                                                    // another field, 中 mode, another app

    const std::wstring& word() const { return word_; }               // "" for none
    size_t typed() const { return typed_.size(); }                   // the letters it was suggested for
    // The panel shows it (now: GetTickCount)
    void shown(uint32_t now) { if (!shown_) { shown_ = true; shown_at_ = now; } }
    PanelView panel() const;
    // The word before the caret and where it begins; "" when nothing may be suggested there (after / or \ : an address or a
    // path, a command; a word longer than what was read).
    static std::wstring word_before(const std::wstring& before);
private:
    enum Expect { Nothing, Letter, Other, Back };                    // the last key's kind: what the next change should show
    void hide() { word_.clear(); row_.clear(); fresh_ = shown_ = false; }
    void ask();
    void finish(const std::wstring& word);                           // a word typed here from its first letter to its end: learned if the lists do not have it
    EngineLink& engine_;
    int accept_ = 0; bool can_replace_ = false;
    Expect expect_ = Nothing; wchar_t letter_ = 0;
    std::wstring before_;                                            // the text before the caret as last read
    std::wstring typed_; bool whole_typed_ = false;                  // the word before the caret, and whether every letter of it was typed here
    std::wstring closed_;                                            // the word Esc was for
    std::wstring word_; std::vector<Candidate> row_;
    bool fresh_ = false, shown_ = false; uint32_t shown_at_ = 0;     // for the text as it is now; on the screen since
    uint64_t seq_ = 0; std::wstring asked_; bool asking_ = false, again_ = false; uint64_t asked_at_ = 0;
};

}  // namespace aqtip
