# AquaDuo 0.1.2 測試版：release 紀錄

狀態：**準備中，還沒發布。** 第 1 節是要貼到 GitHub Release 頁面的內文；第 2 節以後是發布的人自己看的，不貼。
授權的核對沿用 `release-notes-0.1.0.md` §3、§4：這一版附的 ONNX Runtime、WebGPU 元件、DXC、模型和詞庫都跟 0.1.1 一樣。

---

## 1. Release 內文（草稿）

標題：`AquaDuo 0.1.2 測試版`

這一版主要是安全和隱私的修正，建議所有人更新。直接執行新版的安裝程式就好，設定和個人記憶都會保留。

### 密碼欄固定用英文

以前在中文模式下點進密碼欄，會照樣組成注音、跳出候選清單：密碼打不對，旁邊的人也看得到。這些內容沒有被記住，也沒有寫進記錄。

現在一進密碼欄就會自動換成英文，不組字、不顯示清單；離開後回到原本的模式。按「眼睛」顯示密碼時，網頁會把它變成一般的欄位，
這時要自己切到英文。

### 看得出來哪裡不會記住你選的字

瀏覽器可以要求不留記錄，AquaDuo 都會照做：無痕視窗是這樣，**Brave 的所有網頁也是這樣**。以前完全看不出來，會以為是輸入法學不會。

現在在這些地方，右下角的「中／英」會多一個盾牌，滑鼠移上去有說明。打字和選字都不變。不想看到盾牌，可以在設定的「個人記憶」關掉。

「中」和「英」的圖示也重新畫過，跟旁邊的 Wi-Fi、音量一樣粗細。

### 安全修正

我們把整個輸入法檢查了一遍，下面這些問題 0.1.0 和 0.1.1 都有：

- **測試用的開關留在正式版裡：** 如果這台電腦上已經有惡意程式在執行，它可以利用這個開關看到你在其他程式裡打的字。現在正式版完全沒有這個開關。
- **記錄檔可能留下一小段打的字：** 只有輸入法內部的訊息壞掉時才會發生，平常遇不到。現在只記錄是哪一種錯誤。
  想清掉舊的記錄檔，請在工作管理員結束「AquaDuoEngine.exe」，再刪掉 `%LOCALAPPDATA%\AquaDuo\engine.log`；下次打字時引擎會自己再打開。
- **輸入法引擎突然關掉時，按 Enter 會卡住 5 秒：** 現在會馬上送出畫面上的字。
- **一個沒有回應的程式，會拖慢其他程式裡的打字：** 現在最多等 1 秒，就不再等它。
- 引擎的回應壞掉時，正在打的字不會再跟著亂掉；不正常的超長訊息也會直接切斷。

### 下載

| 檔案 | 說明 |
|---|---|
| **AquaDuo-0.1.2-Setup.exe** | 安裝程式（約 221 MB） |
| SHA256SUMS.txt | 檔案的 SHA-256 校驗碼 |

安裝程式**沒有數位簽章**，執行時 Windows 會顯示「Windows 已保護您的電腦」，請按「其他資訊」→「仍要執行」。
系統需求、安裝與移除的步驟請參閱
[使用說明](https://github.com/andy86865486/AquaDuo/blob/aquaduo-v0.1.2/windows/README.md)。
已經開著的程式會繼續用舊版，關掉再打開（或登出再登入）就會換成新版。

這是測試版，可能仍有問題。如果遇到問題，請到 [Issues](https://github.com/andy86865486/AquaDuo/issues) 回報。

### 授權

跟 0.1.0 相同。AquaDuo 是 Dio Hsieh 的 Mac 注音輸入法 [AquaType](https://github.com/dio7153/AquaType) 的非官方修改版，
Windows 版原作者是 [irisgameparadise](https://github.com/irisgameparadise)。模型以 CC BY-NC 4.0 發布，**僅限非商業用途**；
這個版本的完整原始碼就是這個 Release 的標籤。

---

This release is mostly about safety and privacy; everybody should update. Run the new installer: your settings and what
AquaDuo has learned are kept.

**Passwords are typed in English.** In Chinese mode a password field used to compose bopomofo and show the candidate list. Nothing
of it was learned or logged, but the password came out wrong and could be seen on the screen. AquaDuo now switches to English
in a password field by itself, and back when you leave it.

**You can see where nothing is learned.** Private windows, and every web page in Brave, ask input methods to keep nothing, and
AquaDuo does as asked. The 中/英 icon now has a shield there, and its tooltip says why; the shield can be turned off in the settings
(個人記憶). The 中 and 英 icons are drawn anew.

**Security fixes**, all for problems in 0.1.0 and 0.1.1: a switch meant for testing was left in the released program, and malware
already running on the computer could have used it to read what you type in other programs; a damaged internal message could
leave a small piece of typed text in the log file; Enter waited five seconds when the engine had just ended; a program that
does not respond slowed down typing in the others.

---

## 2. 檢查

- **連網：** 用 `release-notes-0.1.1.md` §2 的方法，檢查這一版安裝檔裡的檔案。結果（2026-12-26）：用顯示卡 35 秒、用 CPU 5 秒，想連網都是 0 次。
- **測試開關：** `stage.ps1` 會擋下含有 `AQ_PIPE`、`AQ_TRACE` 的文字服務；安裝檔裡的 64 位元和 32 位元都再查過，沒有。
- **密碼欄和盾牌：** 2026-12-26 在 Brave 的真實網頁和工作列上試過（測試版，同一份程式碼）。
- **不在這一版：** 新的中英混打（還是 0.1.0 的那一版，實驗性、預設關），以及只給開發用的打字紀錄。
- **還沒解決：** 英文補完要存檔時，別的程式讀那個檔超過 0.2 秒，要等下次選字才會補存。

## 3. 發布清單（每一步標了要不要使用者同意）

1. 從乾淨的樹編 Setup.exe（64 位元、32 位元、`aq_decoder_copy`、`build_setup.ps1`），ISCC 沒有警告。
2. 用要裝的那些檔案跑全部測試，再做一次連網檢查。
3. 裝起來試打字（要同意）。
4. push `windows` 分支和標籤 `aquaduo-v0.1.2`，標籤指向編 Setup.exe 的 commit（要同意）。
5. 在 fork 建 Release：先草稿，檢查後改成 pre-release，附 Setup.exe 和 SHA256SUMS.txt（要同意）。
6. 從 Release 頁面下載一次，核對 SHA256。
