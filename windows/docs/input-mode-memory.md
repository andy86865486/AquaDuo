# AquaType Windows：中英模式記憶、標點記憶

中／英在切換輸入法、換程式時怎麼保留，以及「記住上次選的標點」存在哪裡。程式在
`windows/tip/tsf/tip.cpp`（`g_app_mode`、`g_shared_ascii`、`keep_mode()`、`on_shared_ascii()`、`HostImpl` 的標點快取）、
`windows/tip/composer.cpp`（`ask_shared_state()`、`share_ascii()`、`share_punctuation()`）和
`windows/engine/engine.cpp`（`SharedState`）。

## 1. 只記「持續的模式」

會被記住的是持續的中／英：單按 Shift、按工作列的中／英指示器、組字中按 Ctrl+空白鍵切換的模式（`Composer::ascii_global()`）。
Shift+字母打的臨時英文只在這個欄位有效，不記（換欄位就回到原本的模式）。

## 2. 設定「中英模式記憶」

設定 App →「輸入方式」→「中英模式記憶」（登錄檔 `HKCU\Software\AquaType\ModeMemory`，DWORD）：

| 值 | 選項 | 行為 |
|---|---|---|
| 0（預設） | 每個程式各自記住 | 跟微軟注音一樣（§3） |
| 1 | 全部程式共用 | 跟 Mac 一樣：最後選的中／英帶到所有程式（§4） |

## 3. 每個程式各自記住（預設）

- 每個程式（行程）記住自己的中／英：切到別的輸入法再切回 AquaType，中／英保持原樣。
- 「預設輸入模式」只在程式第一次啟用 AquaType 時套用；程式整個關掉重開才再套用。在設定 App 改「預設輸入模式」不會改變已經在打字的程式。
- 同一個程式開新視窗（另一個執行緒的 text service）拿到這個程式最後的中／英。
- Windows 的 Ctrl+空白鍵（中文輸入法的開關）關掉時顯示「英」，切走切回也保持關掉；再按 Ctrl+空白鍵回到「中」。
  組字中按 Ctrl+空白鍵：組字留著，接著打的英文接進組字（`english_while_off_`），重新打開時回到中文。
- 存放：DLL 在程式行程裡的記憶體（`g_app_mode`），每次模式改變寫（`keep_mode()`），`ActivateEx` 讀。
  Windows 把 DLL 卸載的話就忘了，下次回到「預設輸入模式」。

## 4. 全部程式共用

- 在任何程式選的持續中／英，帶到所有程式：切到別的程式、別的欄位、新開的程式都是這個模式（Mac 版的行為，
  見 `third_party/squirrel/sources/Main.swift` 的 selftest：「The mode chosen with a key carries to the next field and application」）。
- 「預設輸入模式」：引擎啟動（登入時，或設定 App 重新啟動它）之後第一個啟用 AquaType 的程式用它，之後就是共用的模式。
  Mac 版也是一樣：輸入法行程啟動時用預設，之後共用。
- **Ctrl+空白鍵關掉不共用**：Windows 的開關是每個程式自己的（跟微軟注音一樣），關掉時顯示「英」，但不會把別的程式變成英；
  共用的是開著時的中／英。組字中關掉、英文接進組字的那段時間也不算選擇。關掉的程式重新打開時，回到它關掉前的中／英。
- 正在組字的程式不會被別的程式的選擇改掉（使用者正在這裡打字，以他看到的模式為準）。
- AppContainer 程式（部分市集 App）連不到使用者的引擎 pipe，在那裡只能各自記住；安全桌面（登入畫面等）也不跟引擎同步。
  Win11 記事本是 MSIX 打包程式，但不是 AppContainer，可以共用。

### 4.1 為什麼存在引擎

共用狀態不能存 HKCU：記事本這類 MSIX 打包程式裡，TSF 寫 HKCU 會進那個程式私有的登錄檔副本，別的程式讀不到。
引擎（`AquaTypeEngine --command serve-pipe`）是所有程式的 text service 都連的同一個行程，所以由它保存。

### 4.2 同步方式（按鍵絕不等引擎）

- 協定：pipe 上的 JSON lines，新的 `schema` 是 `aquatype-ui-shared-state/v1`：
  - `{"op":"get","client_id":C}` → `{"op":"state","client_id":C,"ascii":true|false|null,"punctuation":{鍵:符號}}`
  - `{"op":"set","client_id":C,"ascii":bool}`、`{"op":"set","client_id":C,"punctuation":{鍵:符號}}`（不回覆）
  - 引擎在連線自己的執行緒馬上回答，不排在解碼後面（`Dispatcher::push`）。
- TIP 問引擎的時機：啟用（`ActivateEx`）、欄位取得焦點（`OnSetFocus`）、程式視窗回到前景（`OnSetThreadFocus`）、引擎剛啟動好（`came_up`）。
  回答跟候選字一樣非同步送到（`on_engine` → `on_shared_ascii()`），按鍵照程式現有的模式處理，不等。
- 程式內快取 `g_shared_ascii`：這個程式最後聽到或選的共用模式。新視窗啟用時直接用它，不必等回答。
- TIP 選了新模式（`keep_mode()` 看到持續模式改變）就送 `set`。問題送出後才選的模式，舊的回答不採用（`share_ascii()` 清掉等待中的回答）。
- 引擎回答 `ascii: null`（剛啟動、還沒有模式）：問的程式把自己的模式送給它，成為共用的模式。
  所以設定 App 重新啟動引擎後，下一個取得焦點的程式的模式就是共用模式。
- 中／英只存在引擎記憶體，不寫檔（理由見上面「預設輸入模式」）。
- 只有設定用得到時才問引擎（全部程式共用，或記住上次選的標點）；兩個都沒開時，沒在打字的程式跟以前一樣不會連上引擎。

## 5. 記住上次選的標點（所有程式共用）

- 設定「記住上次選的標點」打開時，從標點清單選過的符號，下次按同一個鍵直接打出。現在所有程式共用，跟中英模式記憶的設定無關。
- 以前存在 `HKCU\Software\AquaType\PunctuationMemory`，在記事本選的只在記事本有效（MSIX 私有登錄檔）。
  現在由引擎存在 state 資料夾（預設 `%USERPROFILE%\.aquatype`）的 `shared_state.json`，重開機也保留。
- 移轉：引擎第一次執行、還沒有 `shared_state.json` 時，從 `HKCU\Software\AquaType\PunctuationMemory` 讀進來（引擎不是打包程式，讀到真的 HKCU）。
  TIP 不再寫那個登錄機碼；在引擎回答之前（例如引擎還在啟動）才讀它當作備用。
- TIP 的標點快取（`g_punct`）：引擎的回答合併進來（引擎有的為準），在這個程式選的立刻生效，同時送 `set` 給引擎。
  引擎剛好不在時選的，只在這個程式有效，直到下次選。
- 「清除個人記憶」不清除標點記憶（跟以前一樣）。
