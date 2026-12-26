# AquaDuo 0.1.1 測試版：release 紀錄

狀態：**2026-12-26 已發布**（pre-release，標籤 `aquaduo-v0.1.1` = 91b7896）。第 1 節是 GitHub Release 頁面的內文；第 2 節以後是發布的人自己看的，不貼。
授權的核對沿用 `release-notes-0.1.0.md` §3、§4：這一版附的 ONNX Runtime、WebGPU 元件、DXC、模型和詞庫都跟 0.1.0 一樣。

---

## 1. Release 內文

標題：`AquaDuo 0.1.1 測試版`

這一版修正 0.1.0 的問題，建議所有人更新。直接執行新版的安裝程式就好，設定和個人記憶都會保留。

### 隱私權：0.1.0 用顯示卡時會連上網路，這一版已關閉

0.1.0 的說明寫「不會連上網路」，這句話不完全正確。AquaDuo 用顯示卡時，附帶的 Microsoft 元件（ONNX Runtime 的 WebGPU 元件）
會自己把錯誤回報傳給 Microsoft，內容包括 Windows 版本、電腦型號、程式名稱，以及它替這台電腦產生的識別碼。
我們攔下它要傳的資料來檢查，裡面**沒有你打的字**，也沒有按鍵。只用 CPU 時不會載入這個元件，但安裝最後的「量測這台電腦」會用到顯示卡。

這一版在載入元件之前就把回報關掉，也關掉了 ONNX Runtime 交給 Windows 的使用記錄；用同樣的方法再檢查一次，沒有再傳送任何資料。
不想等更新的話，在 0.1.0 的設定把「運算方式」改成「CPU」，也可以避免。

### 修正

- **選過一次的字不再到處出現：** 以前送出過一次的詞，會蓋掉別的句子裡讀音相同的字。例如打過「在家」之後，
  「再加一點糖」會變成「在家一點糖」。現在放進別的句子不通順時，就不會換掉原本的字。
- **工作列的搜尋欄看得到候選字了：** 以前在 Windows 的搜尋欄打注音，候選清單不會出現。
- **按截圖鍵不會把字送出去：** 打到一半按 PrtSc 或 Windows 鍵，正在打的字會留著。
- **滑鼠停在候選清單上不會改變選字：** 現在只有按左鍵才算選字。
- **英文補完學到的字比較不會漏存：** 存檔時剛好有其他程式在讀那個檔案，以前這次就不會存。

### 改進

- **候選清單更清楚：** 字的顏色加深、選到的那一列用淡藍底，圖示也重新畫過。
- **設定多了「關於」頁：** 看得到版本、日期、授權和來源。
- **「自動」更常留在 CPU：** 只有 CPU 每打一鍵超過 0.12 秒時，才會改用顯示卡。
- 設定和安裝程式的文字重新寫過，比較好懂。

### 下載

| 檔案 | 說明 |
|---|---|
| **AquaDuo-0.1.1-Setup.exe** | 安裝程式（約 221 MB） |
| SHA256SUMS.txt | 檔案的 SHA-256 校驗碼 |

安裝程式**沒有數位簽章**，執行時 Windows 會顯示「Windows 已保護您的電腦」，請按「其他資訊」→「仍要執行」。
系統需求、安裝與移除的步驟請參閱
[使用說明](https://github.com/andy86865486/AquaDuo/blob/aquaduo-v0.1.1/windows/README.md)。
已經開著的程式會繼續用舊版，關掉再打開（或登出再登入）就會換成新版。

這是測試版，可能仍有問題。如果遇到問題，請到 [Issues](https://github.com/andy86865486/AquaDuo/issues) 回報。

### 授權

跟 0.1.0 相同。AquaDuo 是 Dio Hsieh 的 Mac 注音輸入法 [AquaType](https://github.com/dio7153/AquaType) 的非官方修改版，
Windows 版原作者是 [irisgameparadise](https://github.com/irisgameparadise)。模型以 CC BY-NC 4.0 發布，**僅限非商業用途**；
這個版本的完整原始碼就是這個 Release 的標籤。

---

This release fixes problems in 0.1.0; everybody should update. Run the new installer: your settings and what AquaDuo has
learned are kept.

**Privacy.** We said that 0.1.0 does not use the network. That was not quite right: while AquaDuo uses the graphics card
(which the installer's speed measurement also does), a Microsoft component in it (ONNX Runtime's WebGPU library) sends error
reports to Microsoft by itself, with the Windows version, the computer's model, the program's name and an identifier it
makes for the computer. We caught what it wanted to send and looked: **nothing you type is in it.** 0.1.1 turns this off before
the component loads, along with the usage events ONNX Runtime hands to Windows, and the same check finds nothing sent.

**Fixed:** a word sent once no longer replaces words that sound the same in other sentences; the candidate list shows in the
taskbar's search box; PrtSc and the Windows key no longer send what you are typing; a resting mouse pointer no longer
chooses a candidate; English words learned for completion are saved even while another program reads the file.

**Better:** a clearer candidate list and a new icon, an About page in the settings, and texts that are easier to read.

---

## 2. 連網檢查（2026-12-26）

0.1.0 的說明寫「不會連上網路」，但沒有實際驗證過。這次檢查的結果：

- **我們自己的程式**（引擎、文字服務、設定、解碼器）沒有用到任何網路函式庫，原始碼裡也沒有連網的程式。
- **`webgpu\onnxruntime_providers_webgpu.dll`**（0.5.0 plugin）裡有 Microsoft 的 1DS 回報元件，會用 WinHTTP 連到
  `mobile.events.data.microsoft.com:443`。只在用顯示卡時載入。
- **`onnxruntime.dll`**（1.29.0 官方版）不連網，但預設會寫 ETW 使用事件，由 Windows 依診斷資料的設定決定要不要傳給 Microsoft。
- **檢查方法：** 另寫一個小程式，照引擎的方式載入解碼器、打開顯示卡、解一句話，把 `WinHttpSendRequest`、`WinHttpWriteData`、
  socket 的 `connect` 換成只記錄、不傳送，並在 ONNX Runtime 的匯入表攔下 ETW 事件。
- **0.1.0 的作法：** 30 秒內想傳兩次，每次約 1.2 KB（解壓後 36 KB），都是 `RuntimeError` 事件（「No attribute with this name is
  defined.」），附 Windows 版本、電腦型號、程式名稱和識別碼（存在 `HKCU\SOFTWARE\Microsoft\DeveloperTools\.onnxruntime`）。
  解壓後搜尋按鍵字串和候選的中文字，都沒有。
- **修正：** `aq_dispatch.cpp` 在載入解碼器前設定 `ORT_DISABLE_TELEMETRY=1`（ONNX Runtime 的 Privacy.md 寫的開關），
  `v2_model_cpu.cpp` 建立 `Ort::Env` 後呼叫 `DisableTelemetryEvents()`。
- **修正後同樣的檢查：** 想連網 0 次；`EvaluationStart`／`EvaluationStop` 這類使用事件也不再寫出。

換 ONNX Runtime 或 WebGPU 元件的版本時，要重做這項檢查。

## 3. 發布清單（每一步標了要不要使用者同意；2026-12-26 全部做完）

1. 從乾淨的樹編 Setup.exe（64 位元、32 位元、`aq_decoder_copy`、`build_setup.ps1`），ISCC 沒有警告。
2. 用要裝的那些檔案跑全部測試，再做一次 §2 的連網檢查。
3. 裝起來試打字（要同意）。
4. push `windows` 分支和標籤 `aquaduo-v0.1.1`，標籤指向編 Setup.exe 的 commit（要同意）。
5. 在 fork 建 Release：先草稿，檢查後改成 pre-release，附 Setup.exe 和 SHA256SUMS.txt（要同意）。
6. 0.1.0 的 Release 頁面更正「不會連上網路」那一句，並指到 0.1.1（要同意）。
7. 從 Release 頁面下載一次，核對 SHA256。
