<img src="docs/images/aquaduo.png" width="96" alt="">

# AquaDuo

**中文** | [English](README.en.md)

AquaDuo 是 Windows 10／11 的注音輸入法。即使按錯鍵，AquaDuo 也能判斷你想輸入的內容，列出正確的字詞。所有處理都在你的電腦上進行，不會連上網路。

AquaDuo 以 Dio Hsieh 的 Mac 注音輸入法 [AquaType](https://github.com/dio7153/AquaType) 為基礎，**不是 AquaType 官方版本**。**要找 Mac 版，請到 [dio7153/AquaType](https://github.com/dio7153/AquaType)。**

> AquaDuo is a Zhuyin (Bopomofo) input method for Windows, based on [AquaType](https://github.com/dio7153/AquaType) for Mac by Dio Hsieh. It is not an official AquaType release.

![Windows 10/11](https://img.shields.io/badge/Windows-10%20%2F%2011%20x64-0078D4)
[![License](https://img.shields.io/badge/license-GPL--3.0%20%2F%20Apache--2.0%20%2F%20CC%20BY--NC%204.0-blue)](windows/install/legal/NOTICE.txt)

<img src="docs/images/demo.gif" width="560" alt="按錯了很多鍵，仍然列出正確的句子">

（示範畫面是 Mac 版的 AquaType；AquaDuo 用同一個模型。）

## 下載與使用

- **下載：** [Releases](https://github.com/andy86865486/AquaDuo/releases)，下載最新的「AquaDuo-（版本）-Setup.exe」。目前是公開測試版。
- **安裝、設定、移除與已知限制：** [windows/README.md](windows/README.md)。
- **系統需求：** 64 位元（x64）的 Windows 10 或 11。有 AVX2 的 CPU 最順；比較舊的電腦可以改用獨立顯示卡。

## 特色

- **容錯輸入：** 按到相鄰的鍵、漏按、多按，或前後兩鍵按反時，AquaDuo 會判斷你原本想輸入的字詞。
- **整句輸入：** 連續輸入整句注音，會一次列出完整的句子；也能按 Tab 分段選字。
- **打對的字排在前面：** 候選先列模型認為最可能的兩個，接著就是跟你打的音完全相同的常用字詞，「對欸」「好耶」這類口語也打得出來。
- **個人記憶：** 記住你選過的字詞，下次輸入時優先列出。
- **CPU 或顯示卡都能跑：** 安裝時量測這台電腦用哪個快；沒在打字時不佔資源，全螢幕遊戲在前景時會自動降低負載。
- **可以照微軟注音的習慣：** 標點符號、左右 Shift、中英模式和空白鍵翻頁都能調整。
- **英文補完：** 打英文時提示單字（預設關）。

## 來源與致謝

- **[AquaType](https://github.com/dio7153/AquaType)**，由 Dio Hsieh 開發。AquaDuo 的模型、詞庫和解碼方式都來自這個專案，這個 repo 也是從它 fork 出來的，保留了 Mac 版的原始碼。
- **AquaType 的 Windows 版**最初由 [irisgameparadise](https://github.com/irisgameparadise) 撰寫，包括文字服務、設定視窗、C++ 引擎和 CPU 解碼器，2026 年 10 月[併入 AquaType](https://github.com/dio7153/AquaType/pull/3)。AquaDuo 從那裡接著開發，並參考了同一位作者的[會意注音 Huiyi](https://github.com/irisgameparadise/huiyi) 後來的安全性修正。
- **[鼠鬚管（Squirrel）](https://github.com/rime/squirrel)** 與 [RIME](https://rime.im)，由佛振（Lotem）及貢獻者開發。
- 詞庫、讀音、英文字表和執行元件的來源，請參閱 [windows/install/legal/NOTICE.txt](windows/install/legal/NOTICE.txt)。
- [Claude Code](https://github.com/anthropics/claude-code)（Anthropic）協助撰寫程式碼與文件。

AquaDuo 沒有經過上面各位作者背書。使用 AquaDuo 遇到的問題，請回報到[這裡的 Issues](https://github.com/andy86865486/AquaDuo/issues)，不要回報給他們。

## 授權

- 文字服務與設定視窗：GNU 通用公共授權條款第 3 版（GPL-3.0）。
- 引擎與解碼器：Apache 授權條款 2.0 版（Apache-2.0）。
- 模型：創用 CC 姓名標示-非商業性 4.0 國際（CC BY-NC 4.0），**僅限非商業用途**。模型說明與訓練資料請參閱 [MODEL.md](MODEL.md)；研究中使用時，請引用 [AquaType](https://doi.org/10.5281/zenodo.23289528)。
- 字典資料：依各來源的授權。

Windows 版的完整說明在 [windows/install/legal](windows/install/legal)；根目錄的 [NOTICE.txt](NOTICE.txt) 是 AquaType Mac 版的。
