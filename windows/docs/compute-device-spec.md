# AquaDuo：運算方式（CPU／顯示卡）規格

狀態：設計談定於 2026-12-20，同一天實作了 §3、§4.2–4.3、§5、§6（branch `windows`，2026-12-21 以前叫 `windows-onnx`）。§4.1 的「安裝時量測」在
2026-12-21 隨安裝精靈（Setup.exe，`installer-spec.md`）做好，實機測試另外進行；§6 用 MIT 版，不需要使用者同意任何條款。
量測放在安裝時做、WebGPU 元件跟著 AquaDuo 一起提供，這兩點是同一天依使用者意見改的。
WebGPU 元件用 §6 的第 1 條（ONNX Runtime 官方 MIT 版加 DirectXShaderCompiler 正式版）。
2026-12-21 另外做了 §7 的 AVX 版解碼器（`aquadecoder_avx.dll`），這台 Xeon 上的驗證在 §9，i5-3570 還沒測。

程式在哪裡：
- 設定和判斷：`windows/tip/compute.h`、`compute.cpp`（`decide_compute()`、量測和狀態的登錄檔、CPU 和顯示卡名稱），
  設定值 `Settings::compute_device`（`windows/tip/settings.h`）。
- 設定 App 的「效能」區段：`windows/settings/settings_app.cpp`（`compute_description()`、`compute_status()`、`measure()`）。
- 引擎：`windows/engine/engine.cpp`（`Engine::init_compute()`、`apply_compute()`、`check_power()`、`check_low_impact()`、
  `run_measure()`、`Dispatcher` 的 §5.5）。
- 解碼器：`decoder/native/cpu/v2_model_cpu.cpp`（`OrtSyl::set_device()`、`open_gpu()`、`set_threads()`、`webgpu_ep_path()`）、
  `cpu_ops.cpp`（`default_threads()`、`set_thread_limit()`）、`decoder/native/v2_session.cpp`（`set_low_impact()`）。
  C API：`aq_set_device()`、`aq_device_name()`、`aq_set_low_impact()`（`decoder/native/aquadecoder.h`）。
- 打包：`windows/install/stage.ps1`（`-WebGpu`）、`install.ps1`、`uninstall.ps1`。

## 1. 為什麼要改

- 使用者的 i5-3570（Ivy Bridge，4 核、沒有超執行緒，有 AVX、沒有 AVX2／FMA）只用 CPU 時慢到沒辦法正常打字：
  延遲肉眼可見，感覺約 1 秒，不論長短。用 Gemini 打包的版本（`..\gemini\AquaDuo-win`，附 WebGPU 元件）切到純 GPU 模式
  （`AQ_SYL_GPU=always`，把注音模型交給 RX 6500 XT）後，就沒有可見延遲了。混合模式沒有測過。
- 在這台 Xeon 上模擬（`AQ_ISA=sse AQ_THREADS=2`）的結果是：每鍵中位數 220 ms（乾淨 20 句）、303 ms（長句）。其中注音模型
  佔一半以上，只打 1 個鍵也要 55 ms。實機還會更慢，因為 ONNX Runtime 只能用 AVX、L3 只有 6 MB、記憶體是 DDR3。
- 原因：
  - 沒有 AVX2 的 CPU 會用 `aquadecoder_sse.dll`。（2026-12-21 起，有 AVX 和 F16C 的 CPU，例如 i5-3570，改用
    `aquadecoder_avx.dll`，見 §7。）
  - `num_threads()` 用「邏輯處理器 ÷ 2」，等於假設有超執行緒，所以 4 核只用 2 核。
  - 引擎用 `ABOVE_NORMAL_PRIORITY_CLASS`，打字時會搶走遊戲的 CPU。
- 對照 Mac 版：Mac 的注音模型和語言模型都在 GPU 上跑（MLX）。CPU 只做幾毫秒的小事，所以才可以用 user-interactive QoS。
  Windows 照抄了「優先權高」，重的運算卻留在 CPU 上，結果跟目標相反。

## 2. 目標（依重要性）

1. 打字不影響正在玩的遊戲或正在做的其他工作。
2. 候選字延遲低。
3. 省電。

## 3. 設定「運算方式」

設定 App 新增一個區段「效能」，裡面放下拉選單「運算方式」，值存在 `HKCU\Software\AquaDuo\ComputeDevice`（DWORD）。
引擎啟動時讀這個值，所以改了之後設定 App 會重新啟動引擎（跟其他「引擎啟動時讀」的設定一樣）。

| 值 | 選項 | 做法 |
|---|---|---|
| 0（預設） | 自動（建議） | 照量測結果決定（§4） |
| 1 | CPU | 只用 CPU |
| 2 | 顯示卡（GPU） | 注音模型每鍵都交給顯示卡（`always`）；語言模型仍在 CPU |

- 三個選項各一格（2026-12-22 改版）：選中的那格顯示完整說明（§3.1），另外兩格各用一行說重點，方便比較。視窗大小不變。
- 文字由 DirectWrite 換行（`settings/look.cpp`）：行首不放結束標點，行尾不放開頭括號，英文和數字不拆開；「RX 6500 XT」用
  不換行空白（U+00A0）連在一起。
- 說明下面一行顯示引擎現在用什麼、根據什麼：
  - 「自動」：例如「目前：CPU（量到每鍵約 45 毫秒）」「目前：CPU（還沒量測）」「目前：顯示卡（CPU 每鍵 420 毫秒，顯示卡
    60 毫秒）」「目前：CPU（CPU 每鍵 89 毫秒，顯示卡 112 毫秒，顯示卡沒有比較快）」「目前：CPU（用電池中，不喚醒顯示卡）」
    「目前：顯示卡（還沒量測；這台 CPU 沒有 AVX2）」。
  - 「CPU」：「目前：CPU」。「顯示卡」：「目前：顯示卡（NVIDIA GeForce RTX 3080）」。
  - 選了顯示卡卻不能用時：「找不到可用的顯示卡，目前用 CPU。」
  - 來源：引擎啟動時和每次改變時，把它做了什麼寫到 `HKCU\Software\AquaDuo\ComputeState`（`Setting`、`Gpu`、`Reason`、
    `GpuName`、`GpuError`；`Reason` 是 `compute.h` 的 `ComputeReason`）。設定 App 每 2 秒讀一次，所以改了選項或量完、
    引擎重新啟動後，幾秒內就會更新。引擎還沒寫（剛啟動、沒在跑）時，設定 App 用同一套規則自己推算。
- 旁邊放一個「重新量測…」按鈕（§4.2），狀態下面一行顯示上次量測的日期和結果（「自動」的狀態已經有結果，只顯示日期），或「還沒量測過這台電腦。」「硬體有變更，建議重新量測。」
- 設定視窗分成九頁，「效能」是「關於」前的一頁。改了馬上存檔；引擎要重讀的設定改變後，等 0.8 秒沒有再改，才重新啟動引擎一次。
- 取代 Gemini 版的「切換運算模式.bat」：它改的是使用者環境變數 `AQ_SYL_GPU`／`AQ_SYL_GPU_EP`。
  - 新版安裝時清掉這兩個變數，移除時也清（跟 Gemini 版的 uninstall.ps1 一樣）。
  - 安裝好的引擎（每個使用者一個、所有程式共用的那個，`--command serve-pipe` 而且沒有 `--pipe`）和量測指令**不理會**這兩個
    變數，只在 log 記一行「ignored」。因為安裝前已經開著的程式還帶著舊的環境變數，由它們啟動的引擎也會拿到，不擋掉的話，
    實際用的就會跟設定 App 顯示的不一樣。
  - 這兩個變數保留給量測用：`aq_check`、`serve-ui-jsonl` 和帶 `--pipe` 的測試引擎照樣認得。

### 3.1 設定 App 裡的說明文字

- **自動（建議）**：照量測到的這台電腦速度決定。CPU 夠快就用 CPU，不佔用顯示卡；不夠快而且有顯示卡，就改用顯示卡。
  筆電用電池時不會喚醒獨立顯示卡。換了電腦零件，可以按「重新量測」。不確定的話選這個。
- **CPU**：
  - 優點：近幾年的電腦上候選字最快；不佔用顯示卡。
  - 缺點：舊電腦（大約 2015 年以前，或沒有 AVX2 的 CPU）會明顯延遲；打字時會短暫用到幾個 CPU 核心。
  - 適合：近幾年的桌機或筆電；或是顯示卡要全力給遊戲、繪圖、影片處理的時候。
- **顯示卡（GPU）**：
  - 優點：舊電腦也打得順；CPU 用量大約少一半。（2026-12-22 更正：原本寫「幾乎不佔 CPU」「比較省電」，量過不是，見 §9）
  - 缺點：在新電腦上比 CPU 慢一點（每鍵約多 20～30 毫秒）；筆電每次打字都會喚醒獨立顯示卡，比較耗電；
    玩重度遊戲時要跟遊戲共用顯示卡。
  - 適合：CPU 較舊、但有獨立顯示卡的桌機（例如 i5-3570 加 RX 6500 XT）。
- 每個選項下面都加一行：不論選哪個，沒在打字時都不佔資源；玩全螢幕遊戲時，會自動少用資源。
- 「自動」的說明原本寫「照安裝時量到的」，安裝精靈還沒做，所以改成「照量測到的」。

## 4. 「自動」怎麼決定

### 4.1 只量一次，在安裝時

- 不在每次開機或引擎啟動時量：一來電腦開機時常常正忙，量不準；二來每次結果不同，運算方式會跳來跳去。
- **安裝精靈**（Setup.exe，`installer-spec.md` §5）裡有一步「量測這台電腦」，2026-12-21 做好：
  - 先提醒使用者：量測約需一分鐘，請先關掉遊戲、影片和其他正在跑的程式，量的時候不要操作電腦，不然結果會不準。
  - 勾選框「現在量測（建議）」預設勾選，可以跳過；更新安裝時已經量過、硬體也沒變，就預設不勾，顯示上次的結果
    （引擎的 `--command measure-status` 說的）。
  - 以執行 Setup 的使用者身分呼叫跟「重新量測」同一個量測指令（下面），結果寫進那個使用者的 HKCU。
- 量測已經做好，是引擎的一個指令：`AquaDuoEngine --command measure --decoder-dir <data\decoder> [--log <檔案>]`。
  - 先量 CPU，顯示卡能用的話再量顯示卡（注音模型每鍵走顯示卡，語言模型仍在 CPU）。
  - 用 §5 的客氣設定：低於標準的優先權、平常的執行緒數。
  - 照**打字的速度**送鍵：每鍵之前停 100～250 ms，句首和每 12 鍵停 2 秒（停的時間不算），跟 `winbench/run_gpu_typing.sh`
    一樣。原因：連續送鍵時，這台的 RTX 3080 比 16 核 CPU 快（每鍵 77 對 92 ms），照打字速度就變慢（120 對 92 ms），因為按鍵
    之間顯示卡驅動會降頻（`winbench/RESULTS.md`）。不照打字速度量，會選到實際比較慢的那個。實作時第一版是連續送鍵，在這台
    量到 CPU 91、顯示卡 78 ms，結果選了顯示卡，才改成照打字速度。
  - 測試輸入是 `packaging/check/sentences.tsv` 的句子：第 5 句先暖機（連續送鍵、不計時，第一次執行會編譯和配置記憶體），
    再依序打第 1、2、3、4、6 句，至少打完 2 句，打滿約 20 秒就停。每一鍵都照引擎的做法：解碼、`aq_maintain`，句子之間 `aq_reset`；
    全程固定用精確檔（`aq_set_tier(0)`），CPU 和顯示卡算的是同樣的工作量。
  - 每鍵毫秒數取中位數。
  - 結果存在 `HKCU\Software\AquaDuo\ComputeMeasure`：`CpuMs`、`GpuMs`（0 代表不能用，原因在 `GpuError`）、`Date`、
    `CpuName`（登錄檔的 `ProcessorNameString`）、`GpuName`（DXGI 列出的硬體顯示卡，多張用「 + 」接起來）、`Isa`（解碼器載入的版本：`avx2`／`avx`／`sse`）。
  - 也印一行 JSON（含 p95 和鍵數），成功存檔時結束碼是 0。
  - 在這台 Xeon 上整個量測約 52 秒，量到 CPU 89 ms、顯示卡 112 ms，結論是 CPU。
- 量測結束後顯示結論，例如「這台電腦建議用：顯示卡（CPU 每鍵 420 毫秒，顯示卡 60 毫秒）」。

### 4.2 重新量測

- 設定 App 的「重新量測…」按鈕做同一件事：
  1. 先提醒使用者（跟 §4.1 同樣的話，加上「量測時 AquaDuo 會暫停，量完自動恢復」），按「確定」才開始。
  2. 停掉引擎（它會跟量測搶電腦），在背景執行量測指令，log 寫到 `%LOCALAPPDATA%\AquaDuo\engine.log`。
  3. 量完重新啟動引擎，引擎會讀新的量測結果。
  4. 顯示結論。目前選的不是「自動」時，另外提醒「要照量測結果，請改選「自動（建議）」」。量測失敗時顯示結束碼和 log 的位置。
  - 量測期間不能關視窗，也不能管理或清除個人記憶（那幾個也會停掉引擎，會把量測一起停掉）。這時改的設定照常存檔，
    引擎量完才重新啟動。
- 換了零件：設定 App 拿現在的 CPU 和顯示卡名稱跟量測時存的比，不同就在按鈕旁邊顯示「硬體有變更，建議重新量測。」；引擎啟動時
  發現不同，只在 log 記一行。都不會自己量。

### 4.3 判斷規則

1. CPU 每鍵 **120 ms 以內**：用 CPU，就算顯示卡更快。新桌機和插電的新筆電屬於這種，估計每鍵 40～100 ms。
2. CPU 超過 120 ms，而且顯示卡比 CPU 快：用顯示卡的 `always`。i5-3570 這種舊平台屬於這種。
3. 兩個都不行（舊電腦又沒有獨立顯示卡，或顯示卡沒有比較快）：用 CPU。快速檔和 §5.5 不用另外開：解碼器本來就會在每鍵中位數
   超過 150 ms 時自己換快速檔（beam 48／128，只在句子之間換），§5.5 也只在解碼跟不上打字時才作用。
4. 筆電用電池時不選顯示卡（不喚醒它）。
   - 實作是「用電池時，『自動』一律用 CPU」，沒有分顯示卡是不是獨立的。內顯沒有喚醒的問題，但先不分；ONNX Runtime 有提供
     `Discrete=1` 這類資訊，之後要分再用。
   - 引擎每一句結束（送出）時看一次電源，插電或拔電就重新套用規則。這不是重新量測，只是換用已經量好的結果。
   - 改用 CPU 時，顯示卡的工作階段當場關掉，讓顯示卡可以休眠。改用顯示卡時，工作階段在另一個執行緒開，開好之前照樣用 CPU。
   - 「手動選顯示卡」不受這條影響：說明文字已經寫了筆電每次打字都會喚醒獨立顯示卡。
5. **還沒量過**（安裝精靈做好之前，或量測被跳過）：沒有 AVX2 的 CPU，而且顯示卡能用，就用顯示卡；其他情況用 CPU。
   這是唯一不靠量測的判斷，因為沒有 AVX2 的 CPU 一定很慢。AVX2 看的是解碼器實際載入的版本：`aq_version()` 結尾是 `/avx2`
   才算有，`/avx`（Ivy Bridge 這類只有 AVX 的 CPU）和 `/sse` 都算沒有（引擎的 `decoder_isa()`）。所以用 `AQ_ISA=avx` 或
   `AQ_ISA=sse` 可以在有 AVX2 的電腦上測這條。設定 App 不載入解碼器，用 `cpu_has_avx2()` 直接問 CPU，結論相同。
6. 門檻是 `compute.h` 的 `kCpuFastEnoughMs`。原本是 60 ms，2026-12-22 經使用者同意放寬到 120 ms：開發機量到 CPU 93、顯示卡 75 ms，
   舊規則會選顯示卡，只快約 20 ms，卻要跟遊戲共用顯示卡，打字時顯示卡也多耗約 15 W（§9；CPU 省下多少沒有量），不合 §2 的目標。已經量過的電腦不用重新量測，
   引擎下次啟動就照新規則。每個情況的結果由 `compute_test` 檢查。

「顯示卡能用」的意思是三件事都成立：WebGPU 元件在、ONNX Runtime 找得到 WebGPU 裝置、試跑一次成功。試跑是開好工作階段後，
用 3 個鍵跑一次注音模型（`OrtSyl::open_gpu()`）。

混合模式（`AQ_SYL_GPU=1`）不放進自動，也不放進選單，因為還沒在慢 CPU 的機器上測過。保留成環境變數，供量測用。

引擎怎麼驅動解碼器：
- 安裝好的引擎啟動時，載入模型後、暖機前，照上面的規則呼叫 `aq_set_device(d, 0 或 2)`，再把結果寫到 `ComputeState`。
  `aq_set_device` 第一次切到顯示卡時會開工作階段並試跑，回傳實際用的模式（不能用就是 0，原因在 `aq_last_error()`）；切回 0 會
  關掉顯示卡的工作階段。可以從任何執行緒呼叫，正在跑的解碼不受影響。
- 只有安裝好的引擎這樣做。`composer_test` 和其他帶 `--pipe` 的測試引擎不讀這個設定，結果不受這台電腦的設定影響；要測的話加
  `--installed`。

## 5. 所有模式都套用的「客氣」規則

1. **沒打字時零負擔**：解碼的執行緒算完就睡（`OMP_WAIT_POLICY=PASSIVE`，ORT 不 spin）。原本就是這樣。
2. **優先權低於標準**：引擎從 `ABOVE_NORMAL_PRIORITY_CLASS` 改成 `BELOW_NORMAL_PRIORITY_CLASS`，讓遊戲和其他工作先拿 CPU。
   - 代價是電腦很忙時候選字會慢一點。這是刻意跟 Mac 不同：Mac 在 CPU 上只做輕的工作，Windows 在 CPU 上還有語言模型。
     等哪天語言模型也上 GPU，再重新考慮。
   - 在載入模型之前就設，載入時也不搶 CPU。量測指令也一樣。
   - 實測（這台 Xeon，16 核 32 執行緒；`aq_check` 打前 10 句，背景開 N 個標準優先權的忙碌迴圈）：

     | 背景負載 | 低於標準 p50／p95 | 高於標準 p50／p95 |
     |---|---|---|
     | 沒有 | 93／122 ms | 92／119 ms |
     | 16 個迴圈 | 130／193 ms | 94／122 ms |
     | 24 個迴圈 | 265／397 ms | 95／123 ms |

     CPU 閒著時沒有差別；CPU 被佔滿時，引擎讓出來，候選字變慢。這就是取捨：打字的人在玩遊戲時，遊戲先拿到 CPU。
3. **執行緒數**：用「P 核數 − 1，最少 2，最多 8」（`cpu::default_threads()`）。
   - 實體核心用 `GetLogicalProcessorInformationEx(RelationProcessorCore)` 算，不算超執行緒的虛擬核心。
   - 大小核 CPU 只算 P 核（EfficiencyClass 最高的那一類）。
   - 例：i5-3570 用 3 個，這台 Xeon 維持 8 個，i7-12700（8P＋4E）用 7 個。
   - `AQ_THREADS` 照樣可以覆寫。
   - OpenMP 的區段和 ONNX Runtime 的注音模型都用這個數。
   - 模擬 i5-3570（這台 Xeon 加 `AQ_ISA=sse`）：乾淨 20 句每鍵 p50／p95 從 2 個執行緒的 219／283 ms 降到 3 個的
     162／207 ms，第一名和前三名不變（17、20）。
4. **全螢幕遊戲時讓一步**：有全螢幕程式在執行時，改用 2 個執行緒加快速檔，結束後恢復。不管它在哪個螢幕、是不是在前景：
   在一個螢幕玩遊戲、在另一個螢幕打字，一樣讓。
   - 怎麼判斷（`windows/engine/screen.*`，2026-12-22 改）：`SHQueryUserNotificationState` 回 `QUNS_RUNNING_D3D_FULL_SCREEN` 就算。
     回 `QUNS_BUSY` 時還要真的有一個視窗占滿它的螢幕才算。只看 `QUNS_BUSY` 會誤判：有透明視窗蓋住整個螢幕時
     （錄影、遊戲疊加工具，或操作畫面的程式），Windows 也這樣回報，但使用者其實在用底下一般大小的視窗。
   - 不算占滿螢幕的：桌面、隱藏或在別的虛擬桌面的視窗、點得穿或不接受焦點的視窗（疊加視窗）、有標題列的最大化視窗（工作列
     自動隱藏時，它的邊緣會超出螢幕）。
   - 引擎每次解碼前問一次，最多每秒一次（`Engine::check_low_impact()`），有變化才呼叫 `aq_set_low_impact()`。只有安裝好的
     引擎這樣做。
   - 執行緒：OpenMP 馬上改。ONNX Runtime 的執行緒數在開工作階段時就固定了，所以在背景另開一個 2 個執行緒的工作階段，開好就
     換上，舊的等最後一次執行結束才關（這台約 0.4 秒，開的時候多佔約 100 MB）。
   - 快速檔：從下一句開始（檔位只在句子之間換；還沒開始打句子就馬上換）。期間 `aq_tier()` 仍回報這台電腦平常需要的檔位，
     引擎存起來的檔位不會被全螢幕期間影響。固定的檔位（`AQ_TIER`、`AQ_BEAM_U`、`AQ_FINAL_U`）不變。
   - 實測（這台 Xeon，`AQ_LOW_IMPACT=1 aq_check`）：乾淨 20 句每鍵 p50／p95 193／240 ms（平常 92／118），第一名和前三名
     不變（17、20）。
5. **慢機器跳過注定被中止的解碼**：上一次解碼被下一鍵中止時（代表打字比解碼快），下一次等按鍵停約 40 ms，或上一次算完，
   才開始算最新的按鍵，中間的就不算。解碼跟得上的機器不受影響。
   - 做在引擎的 `Dispatcher`：某個程式的解碼被它的下一鍵中止後，它的下一個要求要等到「到達後 40 ms 內沒有更新的按鍵」才開始；
     這段時間來了更新的按鍵，就換算那個，這一個不算。被中止的解碼在下一個開始前一定已經停了（只有一個工作執行緒），所以
     「或上一次算完」自然成立。有一次解碼算完，就回到不等的狀態。

## 6. WebGPU 元件

做好的打包（2026-12-20 用下面授權分析的第 1 條；2026-12-21 發 release 前改用 0.5.0，見下一段）：
- 安裝資料夾裡放：
  - `webgpu\onnxruntime_providers_webgpu.dll`：ONNX Runtime 官方 MIT 版的 WebGPU plugin（PyPI `onnxruntime-ep-webgpu`
    **0.5.0**，1.31.0.20261029.3，commit c44523c）。
  - `webgpu\dxcompiler.dll`：DirectXShaderCompiler 在 GitHub 的正式版 v1.10.2611（不用 wheel 附的 1.8）。不附 `dxil.dll`。
  - **不附** `webgpu\D3D12\`（D3D12 Agility SDK）。
  - 授權檔：`licenses\webgpu\LICENSE`、`ThirdPartyNotices.txt`（WebGPU plugin，MIT），`licenses\dxc\LICENSE-LLVM.txt`、
    `LICENCE-MIT.txt`（DXC）。
- `stage.ps1 -WebGpu <資料夾>` 從一個有 `webgpu\` 和 `licenses\` 的資料夾複製這些檔案；沒給時用 repo 旁邊的
  `..\webgpu-release`（有的話）。那個資料夾的 README 寫了每個檔案的來源和 SHA256。
  - 每個檔案都要跟驗證過的那份 SHA256 一樣（2026-12-21 換成 0.5.0 時更新），不一樣就停下來。這樣不會不小心附到別的版本，
    例如 Windows ML 套件裡長得很像、但不能散布的那幾個 DLL，或 0.6.0 的 `D3D12\`。換新版時要一起更新 `stage.ps1` 裡的表。
  - 只有含 ONNX Runtime 的建置（`build-ort`）才附；找不到元件時只出警告，這樣裝出來的版本不能用顯示卡。
  - 這些 DLL 不放進 repo（跟 `syl.onnx`、權重一樣）。
- `install.ps1`：更新時會被佔用的檔案清單加上這些 DLL（先改名放一邊，等沒人用了再刪），並清掉使用者環境變數
  `AQ_SYL_GPU`／`AQ_SYL_GPU_EP`（§3）。`uninstall.ps1` 整個資料夾刪掉，也清這兩個變數。以前的測試版留下的 `webgpu\D3D12\`，
  更新時刪掉（Setup 的 `[InstallDelete]`、`install.ps1`）。
- 解碼器找元件的順序（`webgpu_ep_path()`）：`AQ_SYL_GPU_EP`（檔案在才用）→ 解碼器自己資料夾裡的 `webgpu\` → Windows ML
  下載的套件（package family `Microsoft.WinML.ONNX.WebGPU.EP.2`）。這樣不必再靠環境變數指路徑。在這台實測過：有 `webgpu\`
  時用它；拿掉後改用 Windows ML 的套件。安裝好的引擎不理會 `AQ_SYL_GPU_EP`（§3），所以實際上是後兩個。
- 安裝包多約 35 MB（plugin 13.4 MB、dxcompiler 21.4 MB）。0.6.0 時還有 `D3D12\` 11 MB。

**2026-12-21 改用 0.5.0、不附 `D3D12\`**（使用者同意；理由和出處詳見 `release-notes-0.1.0.md` §3）：
- 0.6.0 附的 `D3D12\` 是 Agility SDK **1.721.3 預覽版**。它的授權（NuGet `Microsoft.Direct3D.D3D12` 1.721.3-preview 的
  LICENSE.txt）第 4 條 (e) 禁止散布，沒有正式版的「Distributable Code」一節，而且在正式版推出 30 天後終止（正式版 1.621.0
  在 2026-12-01 推出）。wheel 的 `ThirdPartyNotices.txt` 完全沒提到它。所以不能附在公開發布的安裝包裡。
- 0.5.0（2026-10-29）是最後一個不帶 Agility 的版本：`plugin-ep-webgpu/v0.5.0` 標籤的 release pipeline、`_packaging_utils.py`、
  `build_wheel.py` 都還沒有 Agility（#32795 之後的 0.6.0 才有），DLL 裡也沒有 `AgilitySDK` 字串（0.6.0 的有）。不會去載入
  `D3D12\`，用系統的 D3D12，所以「拿掉 `D3D12\` 會當掉」（下面的實測表）只是 0.6.0 的問題。要求 ONNX Runtime 1.24.4 以上，
  跟 0.6.0 一樣。
- ONNX Runtime 的 main 在 2026-12-10 改用正式版 Agility 1.621.0（#34403），但還沒發布新版 wheel。以後的版本附正式版
  Agility 時，要照正式版條款（使用者同意保護 Microsoft 的條款、indemnify）才能附，到時再評估。
- 實測（這台 Xeon＋RTX 3080，2026-12-21，`aq_check` 加 `AQ_SYL_GPU=always AQ_SYL_GPU_EP=<0.5.0 的 DLL，旁邊放 GitHub 的
  dxcompiler>`，乾淨 20 句）：開發人員模式**關**，GPU 正常、沒有錯誤，第一名 17、前三名 20，每鍵 p50 75／p95 99 ms，
  跟 0.6.0 相同。開發人員模式**開**（使用者同意後暫時打開，測完關回來）：GPU 正常、沒有錯誤、沒有當掉，17、20，p50 74／p95 98 ms。
  同樣開著時，再用 `stage.ps1` 打包出來的那份 DLL（17、20，p50 72 ms），以及旁邊故意留著 0.6.0 的 `D3D12\`（模擬更新沒刪乾淨，
  17、20，p50 73 ms）各測一次，都正常：0.5.0 不理會 `D3D12\`。

以下是當初的授權分析和實測，選第 1 條的根據。

- **授權要先確認**（`licenses\webgpu\LICENSE.txt` 是 Microsoft 的「Windows App SDK／Windows ML WebGPU Execution
  Provider」授權，不是開源授權）。它允許再散布，但有條件：
  1. 只有「Windows App SDK NuGet 套件會放進應用程式的檔案」才算可以散布的程式碼。**查過不符合**：Gemini 附的兩個 DLL 跟
     這台電腦上 Windows ML 下載的系統套件 `Microsoft.WinML.ONNX.WebGPU.EP.2` 0.6.0.0（`C:\Program Files\WindowsApps\...\
     ExecutionProvider\`）裡的檔案逐位元相同（SHA256 一致），是從那裡複製出來的，不是 NuGet 套件放進應用程式的檔案。這個
     套件的設計是每台電腦由 Windows ML 自己向 Microsoft 下載，直接附在安裝包裡散布，很可能不在授權允許的範圍內。
     （DLL 版本 1.32.0，比引擎用的 ORT 1.29 新；plugin EP 可以這樣搭，已經在使用者那台用過。）
  2. 要讓使用者同意保護 Microsoft 程度不低於原授權的條款。安裝精靈可以在安裝時顯示並請使用者同意。
  3. 散布的人要為散布和使用負責、保障 Microsoft（indemnify）。發 release 的人要知道自己承擔這一條。
  4. 不能讓它受「要求公開原始碼」的授權約束。AquaDuo 的引擎和解碼器是 Apache-2.0，不是 copyleft，所以這一條沒有衝突。
- 因為第 1 條，發 release 前要在這幾條路裡選一條（待決定）：
  1. **ONNX Runtime 官方 MIT 授權的版本**：Microsoft 在 PyPI 發布了 `onnxruntime-ep-webgpu`（WebGPU Plugin
     Execution Provider for ONNX Runtime，MIT 授權，DLL 有 Microsoft 的數位簽章）。最新是 0.6.0（2026-11-16）。
     2026-12-20 下載了 Windows x64 的 wheel（18.1 MB，SHA256 跟 PyPI 公布的一致）並拆開檢查：
     - 內容：`onnxruntime_providers_webgpu.dll`（1.32.0.20261116.2，commit 2b68ec0）、`dxcompiler.dll`（1.8.2502.8），
       還有 `D3D12\D3D12Core.dll` 和 `D3D12\d3d12SDKLayers.dll`（D3D12 Agility SDK 1.721 **預覽版**）。
     - **跟 Gemini 附的不是同一份**：Gemini（Windows ML）的是同一天、不同 commit 的版本（.1.0fd30b2），沒有 Agility，
       `dxcompiler.dll` 是 1.9.0。
     - **問題**：README 說這種 Agility 版要開啟 **Windows 開發人員模式** 才能啟用，因為 SDK 是預覽版。不能要一般使用者
       為了輸入法打開開發人員模式，所以照原樣不能用。
     - README 也說，自己編的版本可以不帶 Agility。拿掉 `D3D12\` 資料夾後，它會不會改用系統內建的 D3D12 照常運作，
       還不知道，要在**沒開**開發人員模式的電腦上試（這台電腦有開，試不出來）。
     - 需要 ONNX Runtime 1.24.4 以上（引擎用 1.29，符合）和 Windows 10 1909 以上。
     - 查了 ONNX Runtime 的 PR（2026-12-20）：
       - Agility 是 2026 年 8～10 月才加進來的（#32253、#32795），目的是用預覽版的 shader model，讓 Intel 顯示卡的
         矩陣單元（XMX）加速。`syl.onnx` 不需要這個：Gemini 那份沒有 Agility，在 RX 6500 XT 上已經夠快。
       - #32253 的審查留言說，更新後的 Dawn 在**開發人員模式關閉時會優雅退回**（應該是改用系統的 D3D12）。這是審查者
         的說法，沒有核對過程式碼，要實測確認。
       - #32795 把 Agility 同時打包進 Python wheel 和 NuGet 套件 `Microsoft.ML.OnnxRuntime.EP.WebGpu`，所以官方發布的
         版本都帶 Agility。
     - **實測**（2026-12-20，這台 Xeon＋RTX 3080，`aq_check` 加上 `AQ_SYL_GPU=always`，先用 5 句；開發人員模式暫時關掉、
       測完再開回來）：

       | WebGPU 元件 | 開發人員模式**關**（一般使用者） | 開發人員模式**開** |
       |---|---|---|
       | Gemini（Windows ML 那份） | GPU 正常 | GPU 正常 |
       | 官方版原樣（含 `D3D12\`、dxcompiler 1.8） | **GPU 正常** | 編譯 shader 失敗（DXC E_FAIL），解碼器退回 CPU |
       | 官方版，拿掉 `D3D12\` | **GPU 正常** | **整個程式當掉**（0xC0000409，abort） |
       | 官方版＋dxcompiler 1.9，含 `D3D12\` | GPU 正常 | GPU 正常 |
       | 官方版＋dxcompiler 1.9，拿掉 `D3D12\` | GPU 正常 | 整個程式當掉 |

       - 每一種在 GPU 正常時速度都一樣（5 句每鍵中位數 136～137 ms），選字結果也一樣。
       - 開發人員模式關閉時，官方版確實會優雅退回，改用系統的 D3D12。一般使用者原樣就能用。
       - 開發人員模式打開時，官方版會啟用預覽版 Agility，這時它附的 dxcompiler 1.8 不夠新，換成 1.9 就好了。拿掉
         `D3D12\` 則會讓整個程式當掉；在引擎裡就是引擎當掉。所以**一定要連 `D3D12\` 一起附上**。
       - Gemini 的 dxcompiler 1.9 是 Windows ML 套件裡的，也不能散布。要讓開了開發人員模式的人也能用 GPU，就要改附
         DirectXShaderCompiler 在 GitHub 上的正式版。
       - **GitHub 正式版 DXC 實測**（2026-12-20，開發人員模式**開**）：
         - 版本是 v1.10.2611（2026-12-02，`dxc_2026_11_26.zip`，SHA256 跟 GitHub 公布的一致），`dxcompiler.dll`
           1.10.2611.19，有 Microsoft 簽章。
         - 只把官方版的 dxcompiler 換成它（含 `D3D12\`、**不附 `dxil.dll`**）：GPU 正常，5 句每鍵中位數 139 ms，
           沒有錯誤。再加上 `dxil.dll` 也正常（134 ms），所以 `dxil.dll` 不需要。
         - 授權：`dxcompiler.dll` 是開源的（LLVM Release License／NCSA 和 MIT），可以附。`dxil.dll` 是 Microsoft
           授權（LICENSE-MS，有使用者條款和 indemnify 的條件），不附它正好避開這個問題。
         - 開發人員模式**關**時也測過這個組合（2026-12-20）：GPU 正常、沒有錯誤。乾淨 20 句的結果是第一名 17、前三名 20，
           跟 CPU 和 Gemini 那份相同；每鍵中位數 130 ms、p95 177 ms（RTX 3080，每鍵都走 GPU）。
         - 這台電腦測完後，依使用者決定**讓開發人員模式維持關閉**。以後要重測「開發人員模式開啟」的情況，要先打開它。
     - ONNX Runtime 文件建議 Windows ML 以外的應用程式這樣做：在原本的 ONNX Runtime 之外加入
       `Microsoft.ML.OnnxRuntime.EP.WebGpu`，執行時註冊這個 plugin。Windows ML 文件也有「bring your own EP」，就是自己
       附元件，給離線、受管理的電腦或要固定版本的情況用。所以附官方的 plugin 是正規做法。
  2. **安裝時請 Windows ML 下載**：安裝精靈呼叫 Windows ML 的 ExecutionProviderCatalog，讓它從 Microsoft 下載
     WebGPU 元件到系統。**Windows ML 動態下載的元件只支援 Windows 11 24H2（build 26100）以上**，所以使用者那台
     Win11 23H2 和 Windows 10 都不能用。這也是使用者當初直接附上 WebGPU 元件的原因。
  3. **自己從 ONNX Runtime 原始碼（MIT）編 WebGPU 版，不帶 Agility**：授權單純，但編譯很花工夫（要一起編 Dawn），
     之後每次升級都要重編。實測後第 1 條可行，**不需要這條**。
  4. **照 Gemini 的做法直接附上**：已經驗證能用，但檔案是 Windows ML 套件裡的，授權不允許這樣散布（第 1 條）。
- **效果**：四條路用的都是 ONNX Runtime 同一個 WebGPU 執行元件（Dawn，在 Windows 上走 D3D12），速度應該一樣，
  差別只在版本。Windows ML 本身多的是「自動挑各廠牌專用元件」，但對 `syl.onnx` 沒有幫助。在 RTX 3080 上量過
  （§1 參照 winbench/RESULTS.md）：
  - TensorRT RTX 因為模型是 fp32，整張圖退回 CPU。
  - DirectML 比 CPU 還慢。
  - 只有 WebGPU 比 CPU 快。
  - 所以不經過 Windows ML、直接用 WebGPU 元件，不會比較差。
- **決定（2026-12-20 實測後）：用第 1 條**，已經照這樣打包（本節開頭）。不自己編，也不再照 Gemini 的做法附 Windows ML 的檔案。

## 7. 這次不做（之後再說）

- ~~安裝精靈本身~~：2026-12-21 做好（`installer-spec.md`），安裝時量測直接呼叫 `AquaDuoEngine --command measure`。
  §6 選了 MIT 版，沒有要使用者同意的條款，所以精靈的授權頁只顯示、不必按「同意」。跳過量測的電腦照樣用 §4.3 第 5 條，
  之後可以在設定 App 手動量測（§4.2）。
- ~~沒有 AVX2 的 CPU 多做一個 AVX 版的解碼器~~：2026-12-21 做好，`aquadecoder_avx.dll`，給有 AVX 和 F16C、沒有 AVX2／FMA
  的 CPU（Ivy Bridge，例如 i5-3570）。256 位元的浮點運算用乘加兩道指令代替 FMA；整數運算（int8 的矩陣乘法）在 AVX 只有
  128 位元，跟 SSE 版一樣寬。`aquadecoder.dll` 依序挑 avx2 → avx → sse（CPUID 的 AVX、F16C、OSXSAVE，加上 XGETBV 確認
  作業系統會存 YMM），`AQ_ISA=avx` 可以在有 AVX2 的電腦上強制用它，`aq_version()` 結尾是 `/avx`。Sandy Bridge 沒有
  F16C，照舊用 SSE 版。量到的差別不大（§9）：每鍵省 5～6 ms，因為注音模型在 ONNX Runtime 上（它自己挑指令集，本來就用
  AVX），字模型的矩陣乘法是 int8。
- 把 ONNX 注音模型轉成 int8，給沒有顯示卡的機器。以前手寫的 int8 在長句上有偏差，要先驗證準確度。
- 把語言模型也放上 GPU，那是 Mac 的做法，工作量大。
- 縮小只打 1、2 個鍵時注音模型的固定成本（55 ms）。
- 電池規則分辨內顯和獨顯（§4.3 第 4 條）。

## 8. 還沒解決的問題

- WebGPU 元件的授權：已經選第 1 條（MIT 和 LLVM／NCSA，不附 `dxil.dll`），授權檔跟著安裝。2026-12-21 查了 D3D12 Agility
  SDK：0.6.0 附的預覽版不能散布，`ThirdPartyNotices.txt` 也沒涵蓋，所以改用不帶 Agility 的 0.5.0（§6），開發人員模式開、關都測過。
- **顯示卡和遊戲**：顯示卡這邊沒辦法設優先權，每鍵會在 GPU 上插進幾毫秒的工作，遊戲裡會不會頓要實測。
- ~~全螢幕偵測認 `QUNS_BUSY` 太敏感~~：2026-12-22 改成還要有視窗真的占滿螢幕（§5 第 4 點）。用透明、點得穿的全螢幕視窗重現過：
  Windows 回報 `QUNS_BUSY`，現在不算全螢幕；換成一般的全螢幕視窗就算。全螢幕看影片照舊會讓一步。
- 量測期間如果有人打字，文字服務會自己把引擎叫起來，跟量測搶電腦。量測前的提醒已經請使用者不要操作電腦。

## 9. 驗證

- 這台 Xeon（AVX2、16 核、RTX 3080），2026-12-20 實作後：
  - 量測（§4.1）：CPU 每鍵 89 ms、顯示卡 112 ms，自動選 CPU（規則 3）。
  - 乾淨 20 句（`aq_check`，`OMP_WAIT_POLICY=PASSIVE`）：第一名 17、前三名 20，每鍵 p50／p95 91／118 ms，跟改之前（92／118）
    一樣。執行緒維持 8 個。`--abort` 也通過（332 次中止有 313 次生效，20/20 句第一名相同）。
  - `composer_test`：76 項全過。
  - 優先權改低後，在背景有負載時量了延遲（§5.2 的表）。
  - 手動選顯示卡可以用，而且用的是安裝資料夾裡附的 WebGPU 元件（`stage.ps1` 打包出來的資料夾實測，開發人員模式關閉）。
    每鍵都走顯示卡時，乾淨 20 句連續送鍵是 17、20，p50 76 ms。
  - 引擎在各種情況的判斷（`--installed` 加自己的 pipe，看 `ComputeState`）：
    | 情況 | 結果 |
    |---|---|
    | 自動，這台的量測 | CPU（規則 3） |
    | CPU | CPU |
    | 顯示卡 | 顯示卡（RTX 3080） |
    | 自動，還沒量測 | CPU（規則 5） |
    | 自動，還沒量測，`AQ_ISA=sse`（模擬沒有 AVX2） | 顯示卡（規則 5） |
    | 自動，假的量測 CPU 420／顯示卡 60 ms | 顯示卡（規則 2） |
    | 顯示卡，`AQ_SYL_ONNX=0`（注音模型不在 ONNX Runtime 上） | CPU，「找不到可用的顯示卡」 |
    | 顯示卡，拿掉 `webgpu\` | 顯示卡，改用 Windows ML 的套件（尋找順序第 3 個） |

    每種情況都設了 `AQ_SYL_GPU=always`，引擎都忽略了它。
  - 實機測試（安裝後，同一天，另一個工作階段照測試清單做）：
    - 通過：安裝內容和清掉環境變數；引擎優先權「低於標準」；設定 App 的操作；「重新量測」（CPU 89／顯示卡 114 ms，
      自動選 CPU）；手動顯示卡用安裝資料夾的 `webgpu\`；全螢幕讓一步（用無邊框的全螢幕視窗進出，執行緒在 2 和 8 之間切換）。
    - 顯示卡模式的打字手感沒有逐鍵計時，要使用者自己打幾句。
    - computer use 全螢幕控制電腦時，Windows 回報 `QUNS_BUSY`，引擎一直在讓一步。所以 E 段改用小腳本直接送按鍵，
      不經過全螢幕控制（§8）。
    - engine.log 在引擎執行時別的程式讀不到，因為 `--log` 用 `_wfreopen_s` 開檔，這種檔別人連讀都不行。已改用
      `_wfreopen`，現在可以邊跑邊讀（Mac 本來就可以）。
    - 說明裡「）。」單獨佔一行，已修（§3）。
- AVX 版解碼器（§7），這台 Xeon，2026-12-21：
  - 指令檢查：`dumpbin /disasm` 掃 `aquadecoder_avx.dll` 的 6 個 .obj 和整個 DLL，找 FMA、AVX2（`vpbroadcast*`、`vpermd`、
    gather、256 位元的整數指令等）、BMI、LZCNT、MOVBE、AVX-512，以及 AVX1／F16C 以外所有碰到 ymm 的指令。解碼器自己的
    程式一個都沒有。整個 DLL 有 103 個，全部在微軟的函式庫裡、執行時才依 CPU 選路徑：UCRT 的 `expf`／`logf`／`erff`／
    `log10` 的 FMA3 版、`strnlen`／`wcslen`、`<wchar.h>` 的 `wmemchr`／`wmemcmp`（看 `_Avx2WmemEnabled`）、C++ 函式庫的
    `vector_algorithms`。SSE 版的 DLL 也正好是這 103 個（只差暫存器的分配），所以 AVX 版沒有多出 SSE 版沒有的指令。
    `mk6` 的內圈 16 個 ymm 剛好放得下，沒有存回堆疊。
  - 結果：乾淨 20 句 `AQ_ISA=avx`，第一名 17、前三名 20，跟 avx2、sse 相同。`composer_test` 76 項全過（預設 avx2，
    以及 `AQ_ISA=avx`）。
  - 速度（乾淨 20 句 `aq_check`，`AQ_THREADS=3`，`OMP_WAIT_POLICY=PASSIVE`，注音模型在 ONNX Runtime 上，兩輪交錯跑，
    數字是 p50／p95 ms，分段是 `AQ_V2_TIME` 的每鍵中位數）：
    | | sse | avx | avx2 |
    |---|---|---|---|
    | CPU 模式 | 162／208 | 157／200 | 143／180 |
    | 　注音模型／語言模型／spans | 83／59／8.1 | 83／58／5.2 | 83／46／3.8 |
    | 顯示卡模式（RTX 3080） | 126／170 | 120／160 | 100／133 |
    | 　注音模型／語言模型／spans | 24／83／8.0 | 24／80／5.2 | 24／62／3.7 |
  - 注音模型三種都一樣，因為 ONNX Runtime 自己依 CPU 挑指令集（這台都用 AVX2），所以這台模擬不出 i5-3570 上的注音模型。
    AVX 版快的是浮點的部分：spans 8.1 → 5.2 ms，字模型裡的 gelu 和 lse 少 35% 和 25%（`AQ_PROF`）。字模型的 int8 矩陣
    乘法在 AVX 版反而比 SSE 版慢約 8%，雖然指令比較少（VEX 的三運算元）；可能是這台 Broadwell 在執行 256 位元指令時會
    降頻，Ivy Bridge 沒有這個機制，所以 i5-3570 上應該至少有這台的差距。
- **每鍵的用量**（2026-12-22，這台 Xeon＋RTX 3080，0.1.0 正式版的檔案）：`aq_check` 照打字速度（每鍵前停 100～250 ms，每 12 鍵停
  2 秒）打 4 句、93 鍵，扣掉載入和第一句。CPU 是行程的 CPU 時間（所有核心相加），顯示卡是 Windows 效能計數器 `GPU Engine` 的
  Running Time：
  | | CPU | 顯示卡（`always`） |
  |---|---|---|
  | CPU 時間 | 442 ms | 218 ms |
  | 顯示卡時間 | 0 | 21 ms |
  | 每鍵 p50／p95 | 92／123 ms | 82／122 ms |
  | 整張顯示卡的平均耗電 | 39 W | 54 W |
  - 語言模型仍在 CPU，所以顯示卡模式的 CPU 用量是少一半，不是「幾乎不佔」。CPU 的耗電沒有量，不能說哪個比較省電。
  - 這次顯示卡比 CPU 快一點，安裝時的量測（2026-12-21，CPU 93、顯示卡 75 ms，所以「自動」選了顯示卡）也是，跟更早的
    （112～120 對 89～92 ms）相反。同一台會量出兩種結果，可能跟顯示卡當時的時脈有關，原因還沒查。
  - 玩遊戲時打字會不會讓畫面頓：還沒測（§8）。
- i5-3570＋RX 6500 XT：只能由使用者在那台實測。量測後自動應該選顯示卡，打字不能有可見延遲，玩遊戲時打字不能讓遊戲頓。
  那台目前設了 Gemini 版的使用者環境變數，新版安裝時會清掉，要確認。
- 新平台（Intel 12～14 代、Ryzen 7000／9000）：手邊沒有電腦，目前沒辦法測，§4.3 的門檻之後再調。
