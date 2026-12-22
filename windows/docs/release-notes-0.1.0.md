# AquaDuo 0.1.0 測試版：release 紀錄

狀態：**2026-12-22 已發布**（pre-release，標籤 `aquaduo-v0.1.0` = f99843c）。用 0.9.0 這個號碼準備過兩次（AquaType 名稱的 241389e、AquaDuo 名稱的 2fcd1fc），都沒有發布：
那是 Mac 版 AquaType 的版本號，怕搞混，2026-12-22 改成 AquaDuo 自己的 0.1.0（`windows/VERSION`）。第 1 節是要貼到 GitHub Release 頁面的內文；第 2 節
以後是發布的人自己看的，不貼。§3～§5 記錄的主要是改名前做的事，測試是當時做的。

---

## 1. Release 內文（草稿）

標題：`AquaDuo 0.1.0 測試版`

AquaDuo 的第一個公開測試版。AquaDuo 是 Windows 的注音輸入法，即使按錯鍵，也能判斷你想輸入的內容，列出正確的字詞。
所有處理都在你的電腦上進行，不會連上網路。

AquaDuo 以 Dio Hsieh 的 Mac 注音輸入法 [AquaType](https://github.com/dio7153/AquaType) 為基礎，用同一個模型和詞庫；Windows 版
最初由 [irisgameparadise](https://github.com/irisgameparadise)（[會意注音](https://github.com/irisgameparadise/huiyi)的作者）
撰寫。AquaDuo 不是他們的官方版本，問題請回報到這裡。版本號也是 AquaDuo 自己的，跟 AquaType 的無關。

### 下載

| 檔案 | 說明 |
|---|---|
| **AquaDuo-0.1.0-Setup.exe** | 安裝程式（約 221 MB） |
| SHA256SUMS.txt | 檔案的 SHA-256 校驗碼 |

安裝程式**沒有數位簽章**，執行時 Windows 會顯示「Windows 已保護您的電腦」，請按「其他資訊」→「仍要執行」。
移除請到 Windows 的「設定」>「應用程式」。安裝、設定與移除的步驟請參閱
[使用說明](https://github.com/andy86865486/AquaDuo/blob/aquaduo-v0.1.0/windows/README.md)。

### 系統需求

- 64 位元（x64）的 Windows 10 或 Windows 11。不支援 ARM 版的 Windows。
- 有 AVX2 的 CPU 最順。比較舊的 CPU 也能裝，但只用 CPU 時候選會明顯延遲；有獨立顯示卡的話可以改用顯示卡
  （需要 Windows 10 1909 或以上版本）。

### 特色

- **打對的字排在前面：** 候選先列模型認為最可能的兩個，接著是跟你打的音完全相同的常用字詞；「對欸」「好耶」這類口語
  也打得出來。
- **運算方式：** 「自動」「CPU」「顯示卡」三選一。安裝的最後會量測這台電腦用哪個比較快，「自動」照結果選；
  CPU 較舊、但有獨立顯示卡的電腦，改用顯示卡也能打得順。例如 i5-3570（沒有 AVX2）加 RX 6500 XT 實測：只用 CPU
  每打一鍵約 0.5 秒，「自動」選了顯示卡，每鍵約 0.1 秒。
- **支援比較舊的 CPU：** 自動挑合適的版本（AVX2、AVX、SSE4.1）。
- **不打擾遊戲：** AquaDuo 以較低的優先權執行，沒在打字時不佔資源；全螢幕遊戲在前景時，會自動降低負載。
- **可選的微軟注音習慣：** 標點符號可以改用微軟注音的按法（例如 Ctrl＋' 打出頓號）、左右 Shift 分開設定、
  每個程式各自記住中英模式、空白鍵翻頁、用數字小鍵盤選字。
- **會記住你的選字，也能忘記：** 常選的字會排到前面。標著「記憶」的候選按右鍵就忘記，再按一次復原；也可以在設定裡看全部
  記住的字，刪掉不要的。
- **設定分成八頁：** 改了馬上生效，候選字的大小和配色看得到預覽。候選字和設定視窗可以分別選淺色、深色或跟隨 Windows。
- **英文補完（預設關）：** 打英文時提示單字，可以只在中文句子裡用，也可以在英文模式用。
- **中英混打（實驗性，預設關）：** 不用切換，在中文模式直接打英文，拼對的字會變成英文。還在試驗，可能認錯，按 ↓ 可以改回中文。
- **一個安裝程式：** 64 位元和 32 位元的程式都能用；更新時直接執行新版的安裝程式；移除時可以選擇保留或刪除個人記憶。

### 測試版須知

- 這是測試版，可能仍有問題。如果遇到問題，請到 [Issues](https://github.com/andy86865486/AquaDuo/issues) 回報，
  並附上 Windows 版本、CPU 和顯示卡型號。
- 已知限制請參閱 [使用說明](https://github.com/andy86865486/AquaDuo/blob/aquaduo-v0.1.0/windows/README.md#已知限制)。
- 安裝檔很大，因為模型、詞庫和顯示卡元件都包含在內，安裝時不需要連上網路。
- 移除時預設保留個人記憶；選擇刪除的話，個人記憶無法復原。

### 授權

- 文字服務與設定視窗衍生自鼠鬚管（Squirrel），以 GPL-3.0 發布；這個版本的完整原始碼就是這個 Release 的標籤。
- 引擎與解碼器以 Apache-2.0 發布。
- 模型以 CC BY-NC 4.0 發布，**僅限非商業用途**。
- ONNX Runtime 與它的 WebGPU 元件（Microsoft，MIT）、DirectXShaderCompiler（Microsoft，LLVM Release License 和 MIT）。
- 字典資料來自多個開放來源，各依其授權使用。完整的授權條文在安裝後的「C:\Program Files\AquaDuo\licenses」。
- 安裝時要同意「授權合約」：裡面有 Microsoft 元件（`vcomp140.dll`）的條款，並重申模型只限非商業用途；它不會對其他元件
  增加限制。

---

The first public beta of AquaDuo, a Zhuyin input method for Windows. Even if you press the wrong keys, AquaDuo determines
what you meant to type and suggests the right words. It runs entirely on your PC, offline. AquaDuo is based on
[AquaType](https://github.com/dio7153/AquaType) for Mac by Dio Hsieh and uses its model and dictionaries; the Windows version
was first written by [irisgameparadise](https://github.com/irisgameparadise). It is not an official version of either
author's work.

**Download:** AquaDuo-0.1.0-Setup.exe (about 221 MB). The installer is not code-signed: when Windows shows "Windows
protected your PC", click "More info", then "Run anyway". Uninstall it from Settings > Apps.

**Requirements:** 64-bit (x64) Windows 10 or 11. A CPU with AVX2 works best; on older CPUs a discrete graphics card
keeps typing smooth (Windows 10 1909 or later).

**Also:** right-click a remembered candidate (「記憶」) to make AquaDuo forget it, or manage everything it remembers in the settings; optional
English word completion; and, as an experiment that is off by default, English typed without leaving Chinese mode.

This is a beta and may still have issues. The model is licensed under CC BY-NC 4.0, for non-commercial use only.

---

## 2. SHA256（草稿）

每次重編都會變，等最後的 Setup.exe 編好才算。`SHA256SUMS.txt` 照 Mac 版的格式：每行「64 個十六進位字元、兩個空白、檔名」，
結尾換行：

```powershell
$h = (Get-FileHash dist\AquaDuo-0.1.0-Setup.exe -Algorithm SHA256).Hash.ToLower()
[IO.File]::WriteAllText("dist\SHA256SUMS.txt", "$h  AquaDuo-0.1.0-Setup.exe`n")
```

## 3. D3D12 Agility SDK：發布前要決定（授權檢查的結論）

`stage.ps1` 現在附的 `webgpu\D3D12\D3D12Core.dll`、`d3d12SDKLayers.dll` 是 D3D12 Agility SDK **1.721.3 預覽版**
（NuGet `Microsoft.Direct3D.D3D12` 1.721.3-preview，2026-07-30；`D3D12Core.dll` 跟套件裡的 x64 版位元組數相同，
`d3d12SDKLayers.dll` 多 40 bytes）。查了原始條款：

- **預覽版的授權不允許散布。** 套件的 LICENSE.txt（NuGet 授權頁，10,233 bytes，跟套件裡的同大小）是「Microsoft
  Software License Terms – Microsoft DirectX」的預覽版：
  - 第 4 條 (e) 禁止分享、發布、散布軟體，或交給第三方；**沒有**正式版那一節「Distributable Code」。
  - 第 2 條「Time-sensitive software」：授權在正式版推出 30 天後終止。正式版 1.621.0 已在 2026-12-01 推出
    （Shader Model 6.10 升為正式），所以這份授權大約到 2026-12-31。
  - 第 5 條：預覽版，可能不正常運作。
- **wheel 的授權檔沒有涵蓋它。** `licenses\webgpu\ThirdPartyNotices.txt` 完全沒提到 D3D12 或 Agility；wheel 的
  `LICENSE` 是 MIT。Microsoft 自己把這兩個 DLL 放進 MIT 的 wheel，但 Agility SDK 本身的條款明寫不能再散布，
  MIT 涵不涵蓋這兩個 DLL 並不清楚，不適合拿來公開發布。
- **SDKLayers 是除錯層。** Microsoft 的 Agility SDK 入門文件要開發者把 `D3D12SDKLayers.dll` 從安裝程式拿掉；
  D3D12 Redistributable 規格說它只給開發用的電腦，不該裝到使用者的電腦。只拿掉 SDKLayers、留下 Core 的情況沒測過。
- **ONNX Runtime 已經改用正式版。** main 在 2026-12-10 改成正式版 Agility 1.621.0，並在套件裡附 DXC v1.10.2611
  （#34403），但還沒發布新版的 wheel：PyPI 最新仍是 0.6.0，準備 0.6.1 的分支也還是 1.721.3 預覽版。
- **0.5.0 以前的 wheel 沒有 Agility。** 把 Agility 打包進 wheel 的是 #32795（2026-10-21 合併），但 `plugin-ep-webgpu/v0.5.0`
  標籤（2026-10-27）的 release pipeline、`_packaging_utils.py`、`build_wheel.py` 都還沒有 Agility，v0.6.0 才有。
  0.5.0 和 0.6.0 要求的 ONNX Runtime 都是 1.24.4 以上（引擎用 1.29）。
- **正式版的條件**（1.621.0 的 LICENSE.txt，「Distributable Code」一節）：只有套件裡「distributable files.txt」列出的
  檔案可以散布（這個 93 bytes 的檔案沒讀到，要下載套件）；要在應用程式裡加上主要功能；要讓使用者同意保護 Microsoft
  程度不低於原授權的條款；要為散布和使用保障 Microsoft（indemnify）；不能用 Microsoft 的商標暗示背書。

選項（使用者交給我決定，2026-12-21 選了 **A**，已照做，見表下）：

| | 做法 | 授權 | 要做的事 |
|---|---|---|---|
| A（建議） | 改用 `onnxruntime-ep-webgpu` **0.5.0**：Microsoft 的 MIT wheel，release 流程沒開 Agility（v0.5.0 標籤的 pipeline 沒有 `--use_dawn_agility_sdk`，wheel 13.6 MB，0.6.0 是 18.1 MB），所以不需要 `D3D12\` | 只剩 MIT 和 DXC 的 NCSA／MIT | 下載 wheel（PyPI，13.6 MB）確認沒有 `D3D12\`；在這台測顯示卡（開發人員模式關；開的情況要使用者按 UAC 打開）；更新 `stage.ps1` 的 SHA256 表和 README；Setup.exe 小約 11 MB |
| B | 留 0.6.0 plugin，拿掉整個 `D3D12\`，解碼器在開發人員模式開啟時不用顯示卡 | 同上 | 改程式（偵測開發人員模式，退回 CPU）；開發人員模式開啟的人不能用顯示卡 |
| C | 等 Microsoft 發布附正式版 Agility 1.621.0 的 wheel | 正式版條款：可以散布 `distributable files.txt` 列的檔案，有上面那些條件 | 日期未知；要加使用者同意的條款頁和 indemnify；拿掉 SDKLayers；開發人員模式開、關都要測 |
| D | 只把 `D3D12Core.dll` 換成正式版 1.621.0 | — | **大概不行**：0.6.0 plugin 編譯時要的是 SDK 721 版，版本不合時 Microsoft 文件說建立裝置會失敗 |
| E | 照現在附預覽版 | 預覽版條款不允許 | 不建議 |

**照 A 做了的事（2026-12-21）：**
- 從 PyPI 下載 0.5.0 的 wheel（SHA256 `713b94e7…5b61`，跟 PyPI 公布的一致）：裡面只有 `onnxruntime_providers_webgpu.dll`
  （1.31.0.20261029.3，Microsoft 簽章有效）、`dxcompiler.dll` 1.8、`LICENSE`（MIT，跟 0.6.0 同一份）、`ThirdPartyNotices.txt`，
  **沒有 `D3D12\`**；DLL 裡也沒有 `AgilitySDK` 字串（0.6.0 的有 3 處）。
- 實測（這台 Xeon＋RTX 3080，開發人員模式**關**，0.5.0 的 plugin 加 GitHub DXC 1.10，乾淨 20 句、每鍵都走顯示卡）：
  第一名 17、前三名 20，每鍵 p50 75／p95 99 ms，沒有錯誤，跟 0.6.0 相同。
- 開發人員模式**開**（使用者同意後暫時打開，測完關回來）：17、20，p50 74／p95 98 ms，沒有錯誤、沒有當掉。另外用 stage 出來的
  那份 DLL、以及旁邊留著舊 `D3D12\` 的情況各測一次，都正常。
- `..\webgpu-release` 換成新的一組（README 寫了來源和 SHA256），舊的一組整個搬到 `..\webgpu-release-0.6.0-agility-preview\`。
- repo：`stage.ps1` 的 SHA256 表和說明、Setup 的 `[InstallDelete]`（更新時刪掉以前的測試版留下的 `webgpu\D3D12\`）、
  `install.ps1`（同樣刪掉）、`uninstall.ps1` 的說明、NOTICE、`setup-readme.txt`、`compute-device-spec.md` §6／§8、
  `installer-spec.md` §3／§4／§7。都還沒 commit。
- Setup.exe 重編：221 MB（少 3 MB；`D3D12\` 壓縮後只佔這些），ISCC 沒有警告。
- **還沒做：** 裝新的 Setup.exe 試打字。

另外一件相關的事：`vcomp140.dll`（Visual Studio 的 OpenMP）的 Visual Studio 2022 授權也要求「讓使用者同意保護
Microsoft 程度不低於原授權的條款」。安裝精靈原本的「說明與授權」只顯示、不要求同意。
**2026-12-21 使用者決定加「我同意」頁**：「說明與授權」改成「授權合約」頁（`windows/install/setup-license.txt`，Inno Setup 的
`LicenseFile`），要選「我同意」才能按「安裝」；同一份文字裝到 `licenses\LICENSE-AGREEMENT.txt`。安靜安裝（`/SILENT`、
`/VERYSILENT`）不顯示這一頁，Inno Setup 視為同意。根據：
- 這台用 Visual Studio Build Tools 2022（17.14.45）編譯，附的 `vcomp140.dll`（14.44.35211.0）跟它
  `VC\Redist\MSVC\14.44.35112\x64\Microsoft.VC143.OpenMP\` 裡的逐位元相同。
- Build Tools 的授權（<https://visualstudio.microsoft.com/license-terms/vs2022-ga-diagnosticbuildtools/>，
  `Visual-Studio-2022-Diagnostic-Build-Tools-Agent-License_Update-March-2024_EN-2-1.docx`）第 1 條：它是 Visual Studio
  Community／Professional／Enterprise 的補充授權，要有其中一個的有效授權；本身沒有散布條款。個人開發自己的程式適用
  Community 的 Individual License。
- 所以散布條件照 Visual Studio Community 2022 授權（<https://visualstudio.microsoft.com/license-terms/vs2022-ga-community/>，
  `Visual-Studio-2022-Community-License-EN-3-1.docx`，EULAID `VS_Comm_2022_ENU.1033`）第 4 條「Distributable Code」：
  可散布清單 <https://aka.ms/vs/17/redistribution>（`VC\redist` 底下的檔案）；Distribution Requirements (ii) 要求散布者和
  使用者同意保護它不低於原授權的條款。合約第三條 1–7 對應原授權的 Scope of License、Support、Export Restrictions、
  Disclaimer of Warranty、Limitation on Damages（直接損害最多 5 美元）。
- 合約第一條寫明不對其他元件增加限制：GPL-3.0 §10 禁止加上更多限制，CC BY-NC 4.0 §2(a)(5)(B) 禁止下游限制。

出處（2026-12-21 讀的）：
- 預覽版授權：<https://www.nuget.org/packages/Microsoft.Direct3D.D3D12/1.721.3-preview/License>
- 正式版授權：<https://www.nuget.org/packages/Microsoft.Direct3D.D3D12/1.621.0/License>；套件的檔案清單（含
  `distributable files.txt`）在 NuGet 的 catalog：
  <https://api.nuget.org/v3/catalog0/data/2026.12.02.17.52.57/microsoft.direct3d.d3d12.1.621.0.json>
- Agility SDK 入門（「Build and ship your game」那一段講 SDKLayers）：
  <https://devblogs.microsoft.com/directx/gettingstarted-dx12agility/>
- D3D12 Redistributable 規格（「D3D12 Debug Layer」）：<https://microsoft.github.io/DirectX-Specs/d3d/D3D12Redistributable.html>
- ONNX Runtime：<https://github.com/microsoft/onnxruntime/pull/32253>、<https://github.com/microsoft/onnxruntime/pull/32795>、
  <https://github.com/microsoft/onnxruntime/pull/34403>；0.6.0 的 wheel README（要開發人員模式，因為 SDK 是預覽版）：
  `plugin-ep-webgpu/python/onnxruntime_ep_webgpu/README.md`，commit 2b68ec0
- PyPI 版本清單：<https://pypi.org/project/onnxruntime-ep-webgpu/#history>
- Visual Studio 2022 授權（Community 版，「Distribution Requirements」）：
  <https://visualstudio.microsoft.com/license-terms/vs2022-ga-community/>
- Inno Setup 授權：<https://jrsoftware.org/files/is/license.txt>

## 4. 授權檔核對（2026-12-21）

| 元件 | `windows/install/legal/` | 安裝後的 `licenses\` | 結果 |
|---|---|---|---|
| 文字服務、設定視窗（Squirrel，GPL-3.0） | NOTICE 第 1 條 | `LICENSE-GPL-3.0.txt` | 有 |
| 引擎、解碼器（Apache-2.0） | NOTICE 第 2 條 | `LICENSE-Apache-2.0.txt`、`LICENSE` | 有 |
| 模型（CC BY-NC 4.0） | NOTICE 第 2 條 | `LICENSE-CC-BY-NC-4.0.txt` | 有 |
| ONNX Runtime（MIT） | NOTICE 第 3 條 | `LICENSE-onnxruntime.txt`、`ThirdPartyNotices-onnxruntime.txt` | 有 |
| WebGPU plugin（MIT） | NOTICE 第 3 條 | `webgpu\LICENSE`、`ThirdPartyNotices.txt` | 有。換成 0.5.0 後，NOTICE、`setup-readme.txt`、`installer-spec.md` 已拿掉「D3D12 檔案也是 MIT」的說法 |
| DXC（NCSA、MIT） | NOTICE 第 3 條 | `dxc\` | 有 |
| `vcomp140.dll`（Visual Studio） | NOTICE 第 3 條 | `LICENSE-AGREEMENT.txt` 第三條 | 有。2026-12-21 加了「我同意」頁（§3） |
| 小麥注音（MIT） | 全文 | `THIRD-PARTY-LICENSES.txt` | 有 |
| 教育部辭典（CC BY-ND 3.0 TW） | 出處＋授權連結 | 同左 | 有 |
| 地球拼音、rime-essay（LGPL-3.0） | NOTICE 第 4 條 | `LICENSE-LGPL-3.0.txt`（連同 GPL-3.0 全文） | 有 |
| pypinyin（MIT） | 全文 | `THIRD-PARTY-LICENSES.txt` | 有。pinyin-data、phrase-pinyin-data 只在 NOTICE 提到，沒有各自的 MIT 全文（同一位作者；Mac 版也一樣），可以補 |
| Inno Setup 正體中文語言檔 | — | — | 不需要：Inno Setup 的授權不要求在安裝程式或產品裡標示；repo 裡的 `.isl` 保留了檔頭的署名 |
| 其他詞庫來源（sc-dictionary、jieba、CC-CEDICT、維基百科、ICU、libchewing、Tatoeba、Chinese-Names-Corpus、中華郵政地址資料） | NOTICE 第 4 條、需要全文的有全文 | 同左 | 有，跟 Mac 版的同一段逐字相同 |

## 5. 發布清單（每一步標了要不要使用者同意）

1. ~~**授權決定**~~：§3 選了 A（2026-12-21）；`vcomp140.dll` 的「我同意」頁也加了（2026-12-21，使用者同意）。
   - ~~開發人員模式**開**時測 0.5.0~~：通過（2026-12-21），測完已關回來。
2. ~~依決定改檔案~~：做了（§3「照 A 做了的事」）。這份草稿和 `windows/README.md` 的「待定」2026-12-22 都處理完了。
3. ~~**i5-3570＋RX 6500 XT 實測**~~（使用者做，Win11 23H2，裝的是 2026-12-21 23:09 那份 Setup.exe）：通過。engine.log：
   WebGPU 0.5.0 在 AMD 上能跑，解碼器是 `/avx` 版、3 個執行緒；量測 CPU 每鍵 511 ms、顯示卡 111 ms（p95 143），「自動」選了
   顯示卡（reason 7）；使用者說打字沒有延遲。結果已寫進 release 內文和 `windows/README.md`。玩遊戲時打字的情況沒有回報。
   - 實測看到的兩個小瑕疵，2026-12-22 修了：log 裡解碼器的版本號是很久以前 CMake 設定時的 commit（`032122c`），改成每次
     建置都重新算（`decoder/native/cpu/aq_version.cmake`，有未 commit 的修改時加 `-dirty`），`build_setup.ps1` 也會檢查打包
     的解碼器是不是這個 tree 的 commit；ONNX Runtime 的警告帶終端機顏色碼（`[0;93m`），改成跟 `[aq]` 一樣的純文字
     `[ort W] …`。
4. **commit**（要同意）：文件和授權檔的修改，本機 commit。不 commit DLL、Setup.exe、模型權重、`syl.onnx`。
5. **從乾淨的樹重編**：`git status` 沒有修改；`windows\build-ort` 和 `windows\build32` 用這個 commit 重新設定、重編
   （`aq_decoder_copy` 也要建）；`build_setup.ps1`；ISCC 沒有警告，也沒有「解碼器不是這個 commit」的警告；記下 Setup.exe
   大小。
6. 裝一次重編的 Setup.exe 試打字（這台），算 SHA256，寫 `SHA256SUMS.txt`。
7. ~~**標籤名稱**~~：`aquaduo-v0.1.0`（2026-12-22 定）。前面加 `aquaduo-`，才不會跟上游 Mac 版的標籤（`v0.9.0` 等）撞名。標籤要指向
   第 5 步編 Setup.exe 的那個 commit，GPL 要求的完整原始碼就是這個標籤。
8. **push**（要同意）：`windows` 分支和標籤只 push 到使用者的 fork（andy86865486/AquaDuo），不碰上游。
9. **在 fork 建 Release**（要同意）：先建成**草稿（draft）**檢查，再改成 **pre-release**（跟 Mac 版的「公開測試版」一樣，
   不設成 latest）。標題、內文用第 1 節。
10. **附檔**（要同意）：`AquaDuo-0.1.0-Setup.exe`、`SHA256SUMS.txt`，檔名只有 ASCII（GitHub 會把有空白或其他字元的
    檔名改掉，Mac 的 `build_pkg.sh` 也是這樣規定）。GitHub 自動附的原始碼壓縮檔就是 GPL 的原始碼。
11. ~~**Issues**~~：fork 的 Issues 已經開了（2026-12-22 前，另一個工作階段）。
12. ~~**主 README 連到 Windows 版說明**~~：def5104，README 最上面有 Windows 版的說明和 Releases 連結。
13. 發布後：從 Release 頁面下載一次，核對 SHA256，在乾淨的電腦（或另一個帳號）裝一次。
