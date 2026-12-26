// The person's choices, kept in HKCU\Software\AquaDuo (DWORD values) and shared by the text service, the engine and
// AquaDuoSettings.exe.  Missing values take the defaults below.  The settings app broadcasts kSettingsChangedMessage
// after saving; the text service rereads on that and on activation, the engine reads once at start (the settings app
// restarts it).
#pragma once
#include <optional>
#include <string>
#include <vector>

namespace aqtip {

inline constexpr wchar_t kSettingsKey[] = L"Software\\AquaDuo";
inline constexpr wchar_t kSettingsChangedMessage[] = L"AquaDuoSettingsChanged";   // RegisterWindowMessage name

// Which Shift was tapped.  Either: a key that came without saying (sent by software with no scan code).
enum class ShiftSide { Either, Left, Right };

struct Settings {
    bool sentence_preedit = false;       // 整句直出: the composition shows the sentence; ← → ↓ to go back and pick (Microsoft Bopomofo's way).  Off, as AquaType: the bopomofo, and the list of sentences to pick from
    bool start_english = false;          // 預設輸入模式: the mode the input method starts in, in each app (Chinese, as on the Mac; English, a choice Microsoft Bopomofo offers)
    // 中英模式記憶 (windows/docs/input-mode-memory.md): 0 each app keeps its own 中/英 (Microsoft Bopomofo's way; 預設輸入模式
    // when an app first has the input method), 1 one 中/英 for every app, the last chosen in any (the Mac's way; kept by the engine)
    int mode_memory = 0;
    bool shift_left = true;              // a tap on the left Shift switches 中/英 (both, as on the Mac; one of them, as Microsoft Bopomofo lets you choose)
    bool shift_right = true;             // a tap on the right Shift switches 中/英
    bool caps_english = true;            // CapsLock on types English (AquaType's and Microsoft Bopomofo's way); off: CapsLock is ignored
    bool initial_symbol = false;         // an initial alone then Space types the symbol itself (ㄅ␣ → ㄅ)
    bool bopomofo_candidate = false;     // the bopomofo itself, last in the list (the 「注」 group)
    bool fuzzy_en_eng = false;           // ㄣ/ㄥ   (the three: off as on the Mac, whose decoder has none)
    bool fuzzy_an_ang = false;           // ㄢ/ㄤ
    bool fuzzy_retroflex = false;        // ㄓㄗ ㄔㄘ ㄕㄙ
    bool lexicon_priority = false;       // dictionary words before the model's guesses for 2-4 characters (the Mac keeps the model's order)
    int candidate_size = 1;              // 0 small, 1 medium, 2 large
    int candidate_theme = 0;             // the candidate window: 0 light (the Mac's one scheme), 1 dark, 2 the apps' light or dark mode in Windows
    int window_theme = 2;                // the settings window, apart from the candidates, which lie over other programs: the same three
    // Punctuation (windows/docs/punctuation-composition-spec.md §1).  None of these applies to 整句直出, which keeps its own ways.
    int punctuation_style = 0;           // 標點符號習慣: 0 the Mac's keys (` → ·, [ → 「 ...), 1 Microsoft Bopomofo's (Ctrl+' → 、, Ctrl+[ → 【 ..., the plain keys half width)
    bool punctuation_commit = true;      // 打標點時自動送出: a sentence's end (，。？！；‧ , . ? ! ;) sends the whole composition; other punctuation stays in it
    bool space_paging = false;           // 空白鍵翻頁: Space after a tone turns the page (Windows' way); off, it does nothing (AquaType's)
    // 用數字小鍵盤選字: while the list shows, the numeric keypad's 1-9 pick the n-th on the page shown (the panel still
    // numbers the whole list: on the second page 1 picks the one shown as 10).
    // Off (the default): they join the composition as digits, the way to type 3個 or 2026年 in it.  整句直出's list is
    // always picked from with the digits, the keypad's too, whatever this says.
    bool numpad_select = false;
    bool remember_punctuation = false;   // 記住上次選的標點: a symbol picked from a punctuation's list is what that key types next time
    // 英文補完 (spec §9): 0 off, 1 English typed inside a Chinese composition, 2 that and English typed in 英 mode
    int english_completion = 0;
    // In 英 mode → always takes the word; so does 0 Tab, 1 Space (which puts a space after it), 2 nothing else
    int english_accept = 0;
    // 中英混打 (spec §9.3): English typed in 中 without switching, spelt exactly; Space after it makes it English
    bool mixed_typing = false;
    // The programs where 英 mode suggests and learns nothing: file names (Code.exe).  None stored: skip_apps_default(), so a
    // later version's list reaches whoever never changed theirs.
    std::optional<std::vector<std::wstring>> english_skip;
    static const std::vector<std::wstring>& skip_apps_default();
    const std::vector<std::wstring>& skip_apps() const { return english_skip ? *english_skip : skip_apps_default(); }
    bool skips(const std::wstring& program) const;
    // The shield on 中/英 where the app wants nothing kept of what is typed (tsf/langbar.h); off, the tooltip still says so
    bool unlearned_shield = true;
    // 運算方式 (windows/docs/compute-device-spec.md §3; compute.h): where the syllable model runs - 0 自動 (by the measurement),
    // 1 CPU, 2 顯示卡 (every key on the GPU).  The engine reads it at start.
    int compute_device = 0;

    bool operator==(const Settings& o) const {
        return sentence_preedit == o.sentence_preedit && start_english == o.start_english && mode_memory == o.mode_memory && shift_left == o.shift_left && shift_right == o.shift_right
            && caps_english == o.caps_english && initial_symbol == o.initial_symbol && bopomofo_candidate == o.bopomofo_candidate
            && fuzzy_en_eng == o.fuzzy_en_eng && fuzzy_an_ang == o.fuzzy_an_ang && fuzzy_retroflex == o.fuzzy_retroflex && lexicon_priority == o.lexicon_priority
            && candidate_size == o.candidate_size && candidate_theme == o.candidate_theme && window_theme == o.window_theme && punctuation_style == o.punctuation_style
            && punctuation_commit == o.punctuation_commit && space_paging == o.space_paging && remember_punctuation == o.remember_punctuation
            && compute_device == o.compute_device && numpad_select == o.numpad_select && english_completion == o.english_completion
            && english_accept == o.english_accept && english_skip == o.english_skip && mixed_typing == o.mixed_typing
            && unlearned_shield == o.unlearned_shield;
    }
    static Settings load();
    bool save() const;
    std::string fuzzy_pairs() const;     // the decoder's AQ_FUZZY: key pairs separated by spaces, "0" for none
    bool shift_toggles(ShiftSide side) const {   // does a tap on this Shift switch 中/英?  One that does not say which: if either would
        return side == ShiftSide::Left ? shift_left : side == ShiftSide::Right ? shift_right : (shift_left || shift_right);
    }
    float candidate_text_size() const { return candidate_size == 0 ? 13.f : candidate_size == 2 ? 18.f : 15.f; }   // medium: the Mac's 15 pt
};

// 記住上次選的標點 as earlier builds kept it, in HKCU\Software\AquaDuo\PunctuationMemory (one string value per key; ""
// for none).  Only read now, while the engine's answer has not come: the engine keeps them for every app (a packaged app
// sees its own private copy of this key), and took these over the first time it ran.
std::wstring punctuation_memory(const std::string& key);

// Windows' light or dark mode for apps (Settings > Personalization > Colors, 「應用程式模式」): the settings window and the
// candidate window follow it when their themes say so.  False under high contrast, which has colors of its own.
bool apps_dark_mode();
bool dark_theme(int theme);              // 0 light, 1 dark, 2 apps_dark_mode(); under high contrast never dark

}  // namespace aqtip
