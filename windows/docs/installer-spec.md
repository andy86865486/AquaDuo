# AquaDuo：安裝精靈（Setup.exe）規格

（2026-12-22 之前叫 AquaType，識別碼、資料夾和程式檔名都是那時換的；下面的測試記錄也是用舊名稱做的。）

狀態：設計談定於 2026-12-21，同一天做好，commit 在 branch `windows`（2026-12-21 以前叫 `windows-onnx`；032122c，已 push 到使用者的 fork），在這台
Xeon 上編譯、試跑過，也做了實機測試（§8）。實機測試的三個不通過（移除後要重新開機才能重裝、沒有歡迎頁、說明頁的按鈕是
「下一步」）和四個小問題同一天修好，也重測通過；重測只多找到歡迎頁的版本號沒換進去，已修（這一處還沒再實機看過）。
同一天晚些，安裝的檔案多了 AVX 版的解碼器 `aquadecoder_avx.dll`（`compute-device-spec.md` §7），Setup.exe 重編過，這一版還沒
實機裝過。i5-3570 那台還沒測。2026-12-22 修了「更新時檔案使用中」（§6.2），預覽版測過，也用測試安裝檔實機更新過一次（§8）。第 1–5 節是談定的設計，第 6 節是實作時決定的事，第 7 節是已知限制。

程式在哪裡：
- `windows/install/AquaDuo.iss`：Inno Setup 腳本（頁面、安裝、量測、移除）。
- `windows/install/build_setup.ps1`：打包的人執行，先跑 `stage.ps1`，再跑 Inno Setup 的編譯器 `ISCC.exe`，輸出到 `dist\`。
- `windows/install/user.ps1`：每個使用者自己的步驟（鍵盤清單、登入時啟動、環境變數、讓市集 App 讀得到設定；移除時也可以刪個人記憶、設定和記錄檔）。
  安裝精靈、`install.ps1`、`uninstall.ps1` 共用這一份。
- `windows/install/setup-license.txt`：「授權合約」頁的內容（要選「我同意」才能安裝），也裝成 `licenses\LICENSE-AGREEMENT.txt`。
- `windows/install/legal/`：Windows 版的 `NOTICE.txt` 和 `THIRD-PARTY-LICENSES.txt`（Mac 的在 `packaging/legal/`，不動）。
- 引擎多一個指令 `AquaDuoEngine --command measure-status`（§6.4），給量測頁判斷要不要重新量測。

## 1. 為什麼要做

- 現在的安裝方式：在 repo 裡跑 `stage.ps1` 做出 `dist\AquaDuo-win`，把整個資料夾複製到目標電腦，再用系統管理員身分的
  PowerShell 執行 `install.ps1`。只有開發的人做得到。
- 運算方式「自動」要靠一次量測（`compute-device-spec.md` §4.1）。設計上是在安裝時量，請使用者先關掉遊戲；到現在只有
  設定 App 的「重新量測」按鈕。
- 使用者的另一台電腦（i5-3570，沒有 AVX2；RX 6500 XT；Win11 23H2）只用 CPU 太慢，用顯示卡才順。那台要的是：一個
  Setup.exe，裝的時候當場量測，量完「自動」就選對。

## 2. 工具：Inno Setup 6

- 免費，做出單一 Setup.exe，會在「設定 > 應用程式」登記移除程式，有正體中文介面，可以用 Pascal Script 自訂頁面。
- 用 6.7.3（2026-12-21 用 winget 裝在打包的電腦上，`JRSoftware.InnoSetup`，安裝檔來自官方 GitHub `jrsoftware/issrc`）。
  只有打包的人要裝，使用者不需要。
- 正體中文介面：`ChineseTraditional.isl`。Inno Setup 6.7.3 的安裝包**沒有附**，6.7.3 標籤裡的是 `Unofficial/` 下較舊的
  6.1.0+ 版。改用官方原始碼庫 `main` 上的官方版（維護者 GoneTone，標示 6.5.0+，commit 72a1cb3，2026-12-19），訊息跟 6.7.3 的
  `Default.isl` 一致。2026-12-21 經使用者同意下載，放在 `windows/install/inno/`（來源、SHA256 寫在那裡的 README），打包不用上網。
  授權跟 Inno Setup 相同。
- Inno Setup 的授權（`license.txt`）允許任何用途免費使用、散布做出來的安裝程式，不要求在產品裡標示。6.x 新版起，作者另外
  請商業使用者購買商業授權（編譯器會印「Non-commercial use only」）；AquaDuo 的模型本身就限非商業用途，這裡不需要。
- 打包：`powershell -File windows\install\build_setup.ps1`
  - 先跑 `stage.ps1`（預設 `-Build windows\build-ort`，WebGPU 元件用 `..\webgpu-release\`，照舊檢查 SHA256），再跑 `ISCC`。
  - 版本號取自 `windows/VERSION`，是 AquaDuo 自己的，跟 Mac 版 AquaType 的無關（2026-12-22 起；之前跟 Mac 版共用 0.9.0）。
  - 打包前檢查解碼器的版本（`AquaDuoEngine --version`）是不是這個 tree 的 commit、沒有未 commit 的修改，不是就出警告
    （2026-12-22 起；解碼器的版本號每次建置時重算，`decoder/native/cpu/aq_version.cmake`）。發 release 時不能有這個警告。
  - 輸出 `dist\AquaDuo-<版本>-Setup.exe`，檔名只有 ASCII，跟 Mac 的 `AquaType-<版本>.pkg` 一樣。
  - Setup.exe、模型權重、`syl.onnx`、第三方 DLL 都不進 repo（`dist\` 本來就不在 repo 裡）。
  - ISCC 偶爾在最後寫 Setup.exe 的圖示時失敗（`EndUpdateResource failed ... (110)`，它自己建議把輸出資料夾排除在防毒
    之外），再編一次就好（2026-12-21 遇到一次）。

## 3. 頁面

照 Mac 的 `.pkg`（`packaging/build_pkg.sh`）：歡迎 → 授權合約（要選「我同意」）→ 安裝 → 量測 → 完成。

1. **歡迎**：AquaDuo 是什麼、系統需求、隱私權（完全離線）。跟 Mac 的歡迎頁同樣內容，改成 Windows 的說法。
   Inno Setup 6 預設跳過歡迎頁，要設 `DisableWelcomePage=no`（第一版漏了，實機測試發現）。版本號用 ISPP 的
   `{#AppVersion}` 寫進去：Inno Setup 的訊息只認得 `[name]`、`[name/ver]`，不認得 `[ver]`（重測發現）。
2. **授權合約**（`setup-license.txt`，用 Inno Setup 的 `LicenseFile`）：要選「我同意」才能按「安裝」（§6.3）。預設選的是
   「我不同意」，這時「安裝」是灰的（Inno Setup 自己的行為）。2026-12-21 使用者決定加這一頁，取代原本只顯示、不必按同意的
   「說明與授權」頁（`setup-readme.txt`，已刪），頁數不變。
   - 為什麼要同意：`vcomp140.dll` 是 Visual Studio 2022 的可散布程式碼。這台用 Build Tools 2022 編譯，它的授權是 Visual Studio
     Community／Professional／Enterprise 的補充授權，散布條件照 Visual Studio Community 2022 授權（EULAID
     `VS_Comm_2022_ENU.1033`）第 4 條「Distributable Code」：要讓散布者和使用者同意「保護它不低於原授權」的條款。出處和逐條
     對照：`release-notes-0.1.0.md` §3。
   - 內容：
     - 第一條：各元件和授權（同原本的「說明與授權」）。寫明本合約不對它們增加任何限制：GPL-3.0 §10 禁止加上更多限制，
       CC BY-NC 4.0 §2(a)(5)(B) 禁止下游限制。
       - 文字服務和設定視窗：衍生自鼠鬚管（Squirrel），GPL-3.0（`composer` 照 `SquirrelInputController.swift` 移植；
         commit ae7c20e 起安裝包就附 GPL-3.0 全文，README 也這樣寫）。2026-12-21 使用者決定照 repo 保留。
       - 引擎與解碼器：Apache-2.0。ONNX Runtime 和它的 WebGPU 元件：MIT（0.6.0 附的 D3D12 Agility SDK 預覽版不能散布，
         2026-12-21 改用不帶它的 0.5.0，`compute-device-spec.md` §6）。DirectXShaderCompiler：LLVM Release License（NCSA）和
         MIT。詞庫資料：各來源的授權（小麥注音、教育部辭典、Rime 地球拼音（LGPL-3.0）等）。全文和完整出處在 `licenses\`。
     - 第二條：模型（`data\decoder` 裡的注音模型和語言模型）CC BY-NC 4.0，只限非商業用途。
     - 第三條：Microsoft 元件（`vcomp140.dll`）的條款，只套在這個檔案：授權不是出售、只能作為 AquaDuo 的一部分使用（可以
       連同 AquaDuo 轉散布，接收的人也要同意）、不得規避技術限制或還原工程、不得移除聲明、守法和出口法規、依現狀提供、
       損害賠償最多 5 美元直接損害；當地法律給的更多權利不受影響。對應 Community 授權的 Scope of License、Support、
       Export Restrictions、Disclaimer of Warranty、Limitation on Damages。
     - 第四條：AquaDuo 的免責聲明。
     - 附註（不屬於條款）：安裝位置、移除方式（原本「說明與授權」頁的兩段）。
   - 同一份文字裝到 `licenses\LICENSE-AGREEMENT.txt`（`stage.ps1`），之後還看得到。
   - **安靜安裝**（`/SILENT`、`/VERYSILENT`）不顯示這一頁，Inno Setup 視為同意。
   - Mac 的說明裡有、Windows 沒有的拿掉：MLX、librime（Windows 版沒有這兩個）。
3. **安裝**：做的事跟 `install.ps1` 一樣（§4）。
4. **量測這台電腦**（§5）。
5. **完成**：量測結論、怎麼開始用、什麼時候要登出再登入；勾選框「開啟 AquaDuo 設定」。沒有「上一步」：量測頁在安裝
   之後，Inno Setup 會顯示它，按了只會回去再量一次，所以藏起來（量測頁也藏）。

## 4. 安裝做的事

跟 `install.ps1` 一樣，分兩種：

全機的（安裝精靈本身，以系統管理員身分做）：
1. 先移開安裝資料夾裡的引擎程式（`AquaDuoEngine.exe`），再停掉從那裡執行的引擎，不碰別處的（例如開發用的
   `windows\build-ort\`）。`install.ps1` 只停、不先移開（§6.2）。
2. 會被佔用的檔案（文字服務 DLL 64 和 32 位元、引擎、解碼器（`aquadecoder.dll` 和它挑的 `_avx2`／`_avx`／`_sse` 三個版本）、
   `vcomp140.dll`、`onnxruntime.dll`、設定 App、WebGPU 的 DLL，以及以前的測試版留下的 `webgpu\D3D12\`）刪不掉就改名成 `<檔名>.old-<時間>` 放一邊；以前留下、現在沒人用的 `.old-*` 刪掉。清單跟 `install.ps1` 相同。
3. 複製檔案到 `%ProgramFiles%\AquaDuo`，`AquaDuoEngine.exe` 最後才放（§6.2）。
4. 註冊文字服務 DLL，64 位元和 32 位元（Inno Setup 的 `regserver`，等於 regsvr32）。64 位元失敗就停；32 位元失敗只記錄
   （32 位元的程式不能用 AquaDuo），跟 `install.ps1` 一樣。移除時的反註冊不交給 Inno Setup（§6.6）。
5. 開始功能表的「AquaDuo 設定」（所有使用者，`%ProgramData%\Microsoft\Windows\Start Menu\Programs`）。

使用者自己的（`user.ps1 -Install`，用 `ExecAsOriginalUser` 以**執行 Setup 的那個使用者**身分跑，不是按 UAC 的系統管理員）：
6. 清掉使用者環境變數 `AQ_SYL_GPU`、`AQ_SYL_GPU_EP`（舊的切換工具留下的）。
7. 把「AquaDuo 注音」加到這個使用者的鍵盤（`InstallLayoutOrTip("0404:{clsid}{profile}")`）。
8. 登入時啟動引擎（`HKCU\...\Run` 的 `AquaDuoEngine`）。
9. 讓搜尋欄和市集 App 讀得到設定：在 `HKCU\Software\AquaDuo` 的權限加上「所有應用程式套件」（`S-1-15-2-1`）只能讀。這類程式在
   AppContainer 裡，沒有這一條就讀不到（錯誤 5），在那裡打字全用預設值：中英混打是關的、清單是淺色（2026-12-25 量的）。
   只替安裝的那個帳號加；同一台電腦的其他帳號，或設定被刪掉以後，要再安裝一次才有。

最後（Setup 關掉前，量測之後）：
10. 啟動引擎（`user.ps1 -Start`，照登入時啟動的那一行，以使用者的一般權限；用系統管理員身分跑 Setup 時不啟動）。搜尋欄和市集 App
   不能自己啟動引擎，以前剛裝完、還沒在別的程式打過字時，那裡沒有候選清單。`install.ps1` 不做這一步。

不做的事（跟 `install.ps1` 一樣）：
- 不改任何設定。運算方式、標點等等維持原樣，第一次裝就是預設值。

`install.ps1`、`uninstall.ps1` 照樣能用（開發用），使用者自己的步驟改成呼叫同一份 `user.ps1`。

## 5. 量測這台電腦

- 頁面文字跟設定 App 的「重新量測」一樣：量測約需一分鐘；請先關掉遊戲、影片和其他正在跑的程式，量的時候不要操作電腦，
  不然結果會不準。
- 勾選框「現在量測（建議）」，預設勾選。可以不量，之後在設定 App 的「效能」按「重新量測」。
- 量測：以執行 Setup 的使用者身分跑 `AquaDuoEngine.exe --command measure --decoder-dir "<安裝資料夾>\data\decoder"`
  （加 `--log` 寫到那個使用者的 `%LOCALAPPDATA%\AquaDuo\engine.log`，跟設定 App 一樣），這樣結果才會寫進**那個使用者的**
  `HKCU\Software\AquaDuo\ComputeMeasure`。
  - 先停掉安裝資料夾裡的引擎（文字服務可能在安裝後又把它叫起來了），量完不必再啟動它（§4 最後）。
  - 量的時候顯示一個會動的進度條（Inno Setup 的 marquee 進度頁），視窗不會凍住。
  - 量測印一行 JSON（`cpu_ms`、`gpu_ms`、`choice`…），存檔成功時結束碼是 0。
- 更新安裝、而且已經量過、硬體也沒變（`ComputeMeasure` 的 `CpuName`／`GpuName` 跟現在的一樣，同 `compute.cpp` 的
  `hardware_changed()`）：勾選框預設**不勾**，顯示上次的結果。硬體變了就預設勾選，並說明原因。
- 安靜安裝（`/SILENT`、`/VERYSILENT`）不量測；「自動」照 `compute-device-spec.md` §4.3 第 5 條（還沒量測）決定。
  安靜安裝也不顯示授權合約頁，視為同意（§3）。
- 完成頁顯示結論，例如「這台電腦建議用：顯示卡（CPU 每鍵 420 毫秒，顯示卡 60 毫秒）」；沒量或沒量成功就說怎麼之後再量。
  運算方式不是「自動」時，跟設定 App 一樣提醒要改選「自動（建議）」才會照量測結果。

## 6. 實作時決定的事

### 6.1 安裝步驟寫進 .iss，使用者自己的步驟放 `user.ps1`
- 不直接從 Setup 呼叫 `install.ps1`：它在同一個系統管理員的 PowerShell 裡做全部的事，使用者自己的步驟會落到按 UAC 的那個
  帳號；而且 Inno Setup 不會知道裝了哪些檔案，「設定 > 應用程式」的移除就不完整。
- 全機的步驟用 Inno Setup 本身（`[Files]`、`regserver`、`[Icons]`），移除時它會刪檔、刪捷徑。文字服務 DLL 例外：
  移除時的反註冊和刪檔由腳本做（§6.6）。
- 使用者自己的步驟抽成 `user.ps1`，安裝精靈用 `ExecAsOriginalUser` 執行它，`install.ps1`／`uninstall.ps1` 也呼叫它，
  所以只有一份。安裝精靈不裝 `install.ps1`、`uninstall.ps1`：用 Setup 裝的要從「設定 > 應用程式」移除，不然移除程式的
  登記會留著。從舊的腳本安裝更新時，安裝資料夾裡留下的這兩個檔案會被刪掉。

### 6.2 被佔用的檔案
- `CloseApplications=no`：文字服務 DLL 幾乎載入在每個程式裡（檔案總管也是），Inno Setup 的「關閉應用程式」會列出一長串，
  不能用。改成 `install.ps1` 的作法：複製前把這些檔案改名放一邊（Pascal Script）。
- 已經開著的程式繼續用舊的 DLL，直到程式重開。完成頁說明這一點。
- 引擎要先移開程式、再停，新的最後才放（2026-12-22，`CloseEngine` 和 `[Files]` 的順序）。只停一次不夠：每個載入了文字服務的
  程式，發現引擎的 pipe 不在而 `AquaDuoEngine.exe` 在，就會把它叫起來（`engine_link.cpp` 的 `prestart`、`connect`）。引擎開著
  字典檔時只允許別人讀，那個檔案就不能刪、也不能改名，Setup 停在「檔案正由另一個程序使用」；按「重試」也沒用，因為要
  先重新解壓縮，引擎早就又被叫起來了。2026-12-22 實機更新時就是這樣：10:21:05 停掉引擎，10:21:06 放好新的引擎，
  10:21:18 Claude 桌面程式把它叫起來，10:21:25 換不掉字典檔。
  - 沒有 `AquaDuoEngine.exe` 就沒有東西可以叫起來，舊版的文字服務也一樣，所以只要改安裝腳本。順序不能反過來：停掉之後、
    移開之前的半秒裡，引擎也會被叫起來（測試時就發生了）。執行中的引擎改名後，WMI 仍然用原本的名稱列出，所以找得到。
  - 這也讓「AquaDuoEngine.exe - 應用程式無法正確啟動」（0xc0000034、0xc0000135）的視窗不再出現：那是引擎程式還在、它的
    DLL 已經移走時被叫起來，Windows 直接跳給使用者看的。更新失敗、Setup 退回之後，舊的作法會留下這個狀態，每次叫引擎都跳。
  - 不用的作法：複製資料檔前再停一次（解壓縮一個大檔要好幾秒，那段時間又會被叫起來）；把資料檔改名放一邊（引擎開著時不能改名）。
  - 複製的那段時間（這台約 20 秒）打字只有注音，裝完後引擎自己恢復。
  - `install.ps1` 沒有改：它只複製有變的檔案，模型和字典通常不會重新複製。
- 移除時也一樣改名放一邊，搬到安裝資料夾最上層，只有改過名的檔案排到下次開機時刪除（§6.6）。原本的檔名不能進
  「開機時刪除」的清單：Inno Setup 安裝前會查這份清單，只要有一個檔名跟要裝的檔案相同，就要求先重新開機
  （`PreviousInstallCompleted`），第一版就是這樣讓「移除後馬上重裝」一定要先重開。

### 6.3 固定安裝位置，少幾頁
- 安裝位置固定在 `%ProgramFiles%\AquaDuo`，不顯示選資料夾的頁面（`install.ps1` 也是固定的，Mac 也是）。
- 不顯示開始功能表資料夾的頁面（捷徑直接放在「程式集」，跟 `install.ps1` 一樣，更新時不會多一個）。
- 不顯示「準備安裝」頁：「授權合約」頁（原本是「說明與授權」頁）的按鈕直接是「安裝」。`DisableReadyPage=yes` 不會自己改按鈕的字（文件明寫），
  要在 `CurPageChanged` 改（第一版漏了，實機測試發現）。
- 只支援 64 位元 Windows 10、11 的 x64 電腦（`ArchitecturesAllowed=x64os`）。ARM64 的 Windows 上，x64 的文字服務只會
  載入到模擬執行的 x64 程式裡，所以不裝。
- 介面跟著 Windows 的淺色／深色模式（`WizardStyle=modern dynamic`），跟設定 App 一樣。

### 6.4 引擎的 `--command measure-status`
- 量測頁要知道：量過沒有、上次的結果、硬體變了沒有。顯示卡名稱是 DXGI 列出來的，Pascal Script 拿不到同樣的名稱
  （WMI 的顯示卡清單不一樣，會多出虛擬顯示卡），所以讓引擎說：
  `AquaDuoEngine --command measure-status` 印一行 JSON：`measured`、`cpu_ms`、`gpu_ms`、`date`、`choice`、
  `hardware_changed`、`setting`（目前的運算方式）。不載入模型，很快。用的是 `compute.cpp` 的同一套
  `ComputeMeasure::load()`、`hardware_changed()`、`decide_compute()`。
- 跟量測一樣以執行 Setup 的使用者身分跑，讀的是那個使用者的 HKCU。

### 6.5 怎麼拿到輸出
- `ExecAsOriginalUser` 不能接輸出，Inno Setup 的 `ExecAndCaptureOutput` 又沒有「以原本的使用者身分」的版本。所以用
  `cmd.exe /c "… > "%TEMP%\…json""`：`%TEMP%` 由那個使用者的 cmd 展開，寫進他自己的暫存資料夾，Setup 再讀。
- 一般情況（自己的帳號是系統管理員，按 UAC 的「是」）兩邊是同一個帳號、同一個 `%TEMP%`。另一個帳號輸入密碼提升權限時
  （over-the-shoulder），Setup 讀不到那個檔案：量測照樣做、照樣寫進正確的 HKCU，只是完成頁改說「量測結束了，結果請到
  AquaDuo 設定的『效能』查看」，量測頁的勾選框也照預設勾選。
- 量測時不能用「等程式結束」的 `ExecAsOriginalUser`：等的時候跑馬燈不一定會動。所以不等它（`ewNoWait`），每 50 ms 推一下
  跑馬燈，等 `cmd` 在量測結束時寫的 `ok`／`fail` 檔；讀不到那個檔（over-the-shoulder）時，改看量測的引擎行程（WMI）來了又走了。

### 6.6 移除
- 「設定 > 應用程式」裡的 AquaDuo 執行 Inno Setup 的移除程式，取代使用者用的 `uninstall.ps1`。依序：
  1. 問：「要一併刪除你的個人記憶、設定和記錄檔嗎？」預設**不刪**（按 Enter 就是不刪）。安靜移除時不刪。
  2. 停掉安裝資料夾裡的設定 App；引擎先移開程式再停掉（§6.2），之後就不會再被叫起來，也不會把剛刪掉的個人記憶寫回去。
  3. `user.ps1 -Uninstall`：鍵盤清單拿掉 AquaDuo（`InstallLayoutOrTip` 的 `ILOT_UNINSTALL`）、刪 Run 的 `AquaDuoEngine`、
     清環境變數。選了刪除時加 `-Forget`，也刪 `%USERPROFILE%\.aquaduo`、`HKCU\Software\AquaDuo` 和
     `%LOCALAPPDATA%\AquaDuo`（引擎的 `engine.log`）。
  4. 反註冊文字服務：`regsvr32 /u`，64 位元用 `{sys}`、32 位元用 `{syswow64}` 的（腳本自己跑，見下面）。
  5. §4 第 2 條那些會被佔用的檔案：刪得掉就刪，
     刪不掉就改名成 `<路徑換成底線>.old-<時間>` 搬到安裝資料夾最上層（例如 `x86_AquaDuoTSF.dll.old-…`）。
  6. Inno Setup 刪其餘的檔案、開始功能表捷徑、它自己建的資料夾。
  7. 最後清安裝資料夾裡剩下的（`ClearInstallFolder`）：子資料夾裡還在的檔案（例如以前安裝時放在 `x86\` 的 `.old-*`）一樣
     搬到最上層，子資料夾刪掉（包括從 `install.ps1` 的安裝更新時，Inno Setup 不是自己建、所以不刪的 `data\decoder` 等）。
     最上層剩下的 `.old-*` 排到下次開機時刪除，安裝資料夾也排在它們後面（Windows 只在它空了時刪）。
- 文字服務 DLL 在 `[Files]` 標 `uninsneveruninstall`，Inno Setup 移除時不碰它。原因（看過 6.7.3 的原始碼
  `Setup.UninstallLog.pas`）：移除程式先反註冊、再刪檔，中間沒有讓腳本插手的地方；刪不掉時只能「失敗」或用
  `uninsrestartdelete` 以原本的檔名排到開機時刪除，後者就是「移除後要重開才能重裝」的原因。所以反註冊、刪檔都由腳本做。
  其他檔案也拿掉 `uninsrestartdelete`：該停的程式都停了，萬一還被佔用，第 5、7 步一樣改名。
- 因此移除後不必重新開機，也不再問要不要重開（Inno Setup 自己沒有排任何東西到開機時）。安裝資料夾裡可能留著幾個
  `.old-*`，下次開機時消失；在那之前重裝也可以，新的安裝會先試著刪它們。
- 反註冊時文字服務的 `DllUnregisterServer` 除了 `UnregisterProfile`、`UnregisterCategory`，也刪整個
  `HKLM\SOFTWARE\Microsoft\CTF\TIP\{145D04D2…}`（64 位元的和 `WOW6432Node` 的各刪各的）：只靠那兩個呼叫，實機測試看到
  `Category` 和空的 `LanguageProfile\0x00000404` 留著，重開機也不會清。`uninstall.ps1` 用同樣的 regsvr32，一樣受益。
- Inno Setup 的移除程式**不支援** `ExecAsOriginalUser`（文件：「not supported at uninstall time」），`[UninstallRun]` 也沒有
  `runasoriginaluser`。所以移除時使用者自己的步驟是在提升權限後的移除程式裡跑：一般情況是同一個帳號，結果正確；
  over-the-shoulder 時會落到系統管理員的帳號（§7）。
- 只清執行移除的那個使用者的鍵盤清單、Run、記憶和設定。同一台電腦的其他帳號要自己從鍵盤清單拿掉（文字服務反註冊後也
  不能用了）。跟 `uninstall.ps1` 一樣。

### 6.7 授權檔
- `packaging/legal/` 是 Mac 版的（寫 Mac 的路徑，包括 MLX、librime），不動它。Windows 版另外放在
  `windows/install/legal/`：
  - `NOTICE.txt`：Windows 的元件和路徑（文字服務和設定視窗 GPL-3.0；引擎、解碼器 Apache-2.0；模型 CC BY-NC 4.0；
    ONNX Runtime、WebGPU plugin、DXC、`vcomp140.dll`；詞庫資料）。
  - `THIRD-PARTY-LICENSES.txt`：Mac 那份裡詞庫資料和創用 CC 的部分（Windows 一樣用），拿掉 librime 和 MLX 的部分。
  - `LICENSE-AGREEMENT.txt`：授權合約頁的條款（`setup-license.txt`），NOTICE 開頭有說明（2026-12-21）。
- `stage.ps1` 改用這兩份，不再附 `LICENSE-MLX.txt`。GPL-3.0、LGPL-3.0（地球拼音）、Apache-2.0、CC BY-NC 4.0 的全文照附。
- 從舊的腳本安裝更新時，安裝資料夾裡的 `LICENSE-MLX.txt` 會被刪掉。

### 6.8 其他
- 預設不勾「開啟 AquaDuo 設定」：下一步是按 Win＋空白鍵，不是開設定；量測結果完成頁已經顯示了。
- 安裝記錄：`SetupLogging=yes`，每次安裝在 `%TEMP%` 留一個 `Setup Log *.txt`，實機測試出問題時看得到每一步。
  移除也一樣（`UninstallLogging=yes`，從「設定 > 應用程式」移除時在 `%TEMP%` 留 `Uninstall Log *.txt`）。
- 移除程式在「設定 > 應用程式」顯示為「AquaDuo」，圖示用設定 App 的（AquaDuo 的圖示）。
- `AppId` 固定為 `{C2BF792F-84A5-4362-B95C-1EA9C3A280A0}`，以後每個版本都要用同一個，更新才會認得。

## 7. 已知限制（只記錄，這次不解決）

- Setup.exe 沒有數位簽章，SmartScreen 會警告「Windows 已保護您的電腦」，要按「其他資訊」→「仍要執行」。
- 安裝包很大：要裝的資料夾約 354 MB（`data` 287 MB、`webgpu` 46 MB；2026-12-21 拿掉 `D3D12\` 後 `webgpu` 約 35 MB）。
  實際 Setup.exe 大小和壓縮時間見 §8。
- 目標包括 Windows 10 和 Windows 11 23H2（使用者的 i5-3570）。WebGPU 元件要 Windows 10 1909 以上；更舊的 Windows 10
  一樣能裝，只是不能用顯示卡（解碼器退回 CPU）。
- over-the-shoulder 提升權限（標準使用者輸入另一個系統管理員帳號的密碼）：
  - 安裝：使用者自己的步驟和量測都以原本的使用者身分做，正確；只是量測結果和「硬體沒變」的判斷在 Setup 裡讀不到（§6.5）。
  - 移除：使用者自己的步驟落到系統管理員的帳號，原本使用者的鍵盤清單、Run 和（選了刪除的話）記憶不會清掉（§6.6）。
- 另一個登入中的使用者（快速切換使用者）的引擎正在跑時，可能停不掉，它開著的模型檔會讓複製失敗（Inno Setup 會問「重試／
  略過」）。請先登出其他帳號。
- 更新時複製檔案的那段時間裡才打開的 32 位元程式，找不到引擎程式，會記成 `x86\` 裡的路徑（`engine_link.cpp` 的
  `default_launch`），之後自己叫不動引擎，要等別的程式或下次登入啟動引擎，或把那個程式重開。以前這段時間不到一秒，
  引擎最後才放之後約 20 秒。要改文字服務才能解決。
- 量測期間有人打字，文字服務會把引擎叫起來跟量測搶電腦（`compute-device-spec.md` §8）。頁面已提醒不要操作電腦。
- 量測在慢的電腦上會超過一分鐘（量的是固定的句子，CPU 每鍵 400 ms 的話約 2–3 分鐘），提醒文字照設定 App 寫「約需一分鐘」。
- D3D12 Agility SDK：2026-12-21 查過，0.6.0 附的預覽版授權禁止散布，`ThirdPartyNotices.txt` 也沒涵蓋。改用不帶它的
  WebGPU plugin 0.5.0，安裝包不再附 `webgpu\D3D12\`，更新時刪掉舊的（`[InstallDelete]`）。說明頁的 MIT 照舊正確。
- 移除程式要求系統管理員權限，所以從「設定 > 應用程式」移除時也會跳 UAC。
- 移除時還被載入的文字服務 DLL，以 `.old-*` 留在 `%ProgramFiles%\AquaDuo`，下次開機才消失（§6.6）。
- 「開機時刪除」的清單（`PendingFileRenameOperations`）裡，每次移除都會多幾筆：還沒刪掉的 `.old-*` 會重複排，安裝資料夾
  本身也排一筆。移除後又重裝時，那筆「刪除安裝資料夾」還在，開機時資料夾不是空的，Windows 會略過（Inno Setup 自己排
  資料夾也是這樣）。重開後是否如此，要在下次自然重開機時確認（重測的 R5）。
- 預覽版（`/DPreview`）的移除程式不跑 `user.ps1`、不反註冊（會反註冊到真正安裝的那份），只能試檔案的部分；
  它沒有系統管理員權限，排到開機時刪除會失敗（只記錄）。

## 8. 驗證

2026-12-21，這台 Xeon（Windows 11 26200）：
- 建置：`cmake --build windows\build-ort --target composer_test AquaDuoTSF AquaDuoSettings AquaDuoEngine aq_decoder_copy`
  （code page 950）；`composer_test` 76/76。`AquaDuoEngine --command measure-status` 印出
  `{"measured":true,"setting":0,"cpu_ms":89,"gpu_ms":112,"date":"2026-12-20","choice":"cpu","hardware_changed":false}`，0.27 秒。
- `build_setup.ps1`：要裝的資料夾 354 MB，`dist\AquaDuo-0.9.0-Setup.exe` **224 MB**（234,820,820 bytes），`lzma2/max`
  加 solid 壓縮，ISCC 花 **74 秒**，沒有警告。
- 試跑（`/DPreview=<資料夾>` 編出不需要系統管理員的版本，裝到 scratchpad，`/VERYSILENT`）：
  - 檔案完整（`install.ps1`／`uninstall.ps1` 沒有裝，`user.ps1` 有；`licenses\` 是 Windows 版的 NOTICE，沒有 MLX）。
  - `measure-status` 以使用者身分透過 `cmd` 跑，輸出從 `%TEMP%` 讀回、解析正確。
  - 更新情境：安裝資料夾裡的引擎正在跑、`AquaDuoTSF.dll` 被另一個行程載入。Setup 只停掉那個引擎（真正安裝在
    Program Files 的引擎沒被碰），DLL 改名成 `.old-<時間>`；載入的行程結束後再裝一次，`.old-*` 被刪掉。
  - 安靜安裝不量測。
- 沒在這台試的（要 UAC 或圖形介面，交給實機測試）：註冊文字服務、`user.ps1` 以原本使用者身分執行、各頁的版面、量測頁的
  跑馬燈和真正的量測、完成頁、移除和「要不要刪除記憶和設定」。

實機測試，2026-12-21，同一台 Xeon（另一個工作階段做，使用者按精靈的按鈕；這台沒開 UAC）：
- 通過：從 964c607 的腳本安裝更新、量測頁（量過且硬體沒變時不勾；真的量測 36 秒，跑馬燈會動；這次結論是顯示卡，
  CPU 每鍵 93 毫秒、顯示卡 75 毫秒）、完成頁、記事本打字、移除時保留和刪除記憶、刪除後重裝（沒量過）、還原備份。
- 不通過：移除後不重開機就不能重裝（「準備安裝程式」頁要求重新開機）；沒有歡迎頁；說明頁的按鈕是「下一步」，頁面上卻寫
  「請按一下 [安裝]」。
- 小問題：移除後留下 `HKLM\...\CTF\TIP\{87FA8DDA…}`；重開機後留下空的子資料夾；選刪除時 `engine.log` 沒刪；完成頁有
  「上一步」。
- 沒做：安靜安裝（選做）。i5-3570 那台還沒測。

修正（同一天，§3、§6.2、§6.3、§6.6）之後：
- 建置（文字服務 64 和 32 位元都重編）；`composer_test` 76/76；Setup.exe 224 MB，ISCC 70 秒，沒有警告。
- 預覽版試跑：歡迎頁的字放得下（這台的 DPI 下需要 305 px，有 319 px）。安裝後用兩個行程載入 64、32 位元的
  `AquaDuoTSF.dll`，再放一個載入中的舊 `.old-*` 在 `webgpu\`，然後移除：兩個 DLL 改名搬到最上層，舊的也搬上來，子資料夾
  都刪掉；Inno Setup 記錄「Removed all? Yes」「Need to restart Windows? No」，沒有問要不要重開。（排到開機時刪除那一步在
  預覽版因為沒有系統管理員權限而失敗，是預期的。）

實機重測，2026-12-21 12:15–12:38，同一台 Xeon（同一個測試工作階段；從第一版 Setup 裝的更新）：
- 更新安裝：歡迎頁出現、字沒被切掉，但最後一行是「這是 AquaType [ver] 測試版。」（已改成 `{#AppVersion}`，ISPP 前處理後確認
  是「0.9.0」，重編的 Setup.exe 224 MB、69 秒、沒有警告；這一頁還沒再實機看過）。說明頁的按鈕是「安裝」，量測頁和完成頁沒有
  「上一步」。
- 移除，保留：沒問要不要重新開機；腳本的 `regsvr32 /u` 兩個都成功，兩個 DLL 改名搬到最上層；`Removed all? Yes`；
  安裝資料夾只剩 3 個 `.old-*`、沒有子資料夾；開機時刪除的清單裡只有 `.old-*` 和資料夾本身；`CTF\TIP`（含 `WOW6432Node`）
  和 CLSID 都沒了；記憶、設定、`engine.log` 都在。
  - 記錄裡 Inno Setup 另外又反註冊了一次（檔案已經不在，失敗、不影響）：來自第一版 Setup 寫的移除記錄（`regserver`，
    記錄是累加的）。從新版裝起的那次移除（下一條）沒有這兩行，所以只有從第一版測試版更新的才會有。
- 移除後不重開、馬上重裝：直接進到安裝，記錄裡沒有 `Found pending rename or delete`。記事本打「謝謝你」標著「記憶」。
- 移除並刪除（使用者先備份）：`.aquaduo`、`HKCU\Software\AquaDuo`、`%LOCALAPPDATA%\AquaDuo` 都刪了；不重開又重裝也
  直接裝好。之後照備份還原，跟備份逐字相同。
- 還沒看：重開機後 `.old-*` 消失、AquaDuo 還在而且能打字（R5，等下次自然重開機）。
- 附帶觀察（不是安裝精靈的事）：還原個人記憶時，還載入著文字服務的程式會立刻把引擎叫起來，讀到還原前的空資料；
  還原後要再停一次引擎。

授權合約頁，2026-12-21（這台 Xeon）：
- `build_setup.ps1`：Setup.exe 221 MB，ISCC 68 秒，沒有警告；`licenses\LICENSE-AGREEMENT.txt` 跟 `setup-license.txt` 逐位元相同。
- `/DPreview` 版開到這一頁看：標題「授權合約」，條款文字（UTF-8）顯示正常；預設選「我不同意」，「安裝」是灰的；選「我同意」後
  「安裝」可以按。按「取消」→「是」結束，沒有安裝任何東西。附註那段在背景捲不下去，沒看到畫面（檔案內容核對過）。
  （預覽版編譯時有兩個「變數沒用到」的提示，只在 `/DPreview` 的分支，正式版沒有。）
- 正式版還沒實機裝過這一頁。

更新時「檔案使用中」的修正，2026-12-22（這台 Xeon，`/DPreview` 版裝到 scratchpad，`/VERYSILENT`；壓縮改成跟正式版一樣的
LZMA2，讓複製花的時間接近真的）：
- 測法：一個測試程式用文字服務自己的 `engine_link.cpp` 模擬 110 個開著的程式，大約每 0.1 秒就有一個去叫引擎，也載入安裝好的
  `AquaDuoTSF.dll`；引擎是真的，用自己的 pipe 和資料夾，不碰安裝好的 AquaDuo。
- 修正前的腳本：更新兩次都停在 `dictionary_fallback.v1.aqds`（代碼 32）然後退回，跟實機一樣。
- 修正後，複製期間都有程式在叫引擎：更新、同一版重裝、第一次安裝、裝在上一次更新失敗的資料夾上，都裝完了；每次 34 個檔案跟
  要裝的逐一比對相同；從停掉舊引擎到放好新引擎，沒有任何引擎啟動；裝完約 0.2 秒後新的引擎就被叫起來。
- 移除：引擎停掉後沒有再啟動，資料夾只剩還被載入的 `AquaDuoTSF.dll.old-…`（預覽版沒有權限排到開機時刪除，是預期的）；
  沒有程式載入時資料夾整個消失，馬上重裝也裝得完。
- 正式版的腳本編譯過（`/O-`，不產生檔案），沒有警告。
- 錯誤視窗（第一輪測試時在畫面上跳出過一次 0xc0000034），另外測一輪：每 0.08 秒強制啟動一次引擎，已經有引擎在跑也照樣
  啟動，比真的程式更密；測試程式先設 `SetErrorMode`，不讓視窗跳出來，改看每個引擎的結束代碼，0xC… 就是會跳視窗的。
  - 修正前：更新卡住、退回之後 22 次（0xc0000135）；移除 6 次，其中 1 次跳 1 個。
  - 修正後：0 次。更新、同一版重裝、第一次安裝、中途失敗退回、退回後再裝、移除 6 次；從移開到放好新引擎，每次安裝都有兩百多次
    想啟動而沒有東西可以啟動。
- 實機更新一次（同一天 10:58，另一個工作階段用含這個修正的測試安裝檔，有系統管理員權限，照安裝記錄）：10:58:49 移開並停掉引擎，
  10:59:12 放好新的，沒有檔案使用中，`user.ps1` 結束代碼 0；系統記錄裡沒有錯誤視窗。
