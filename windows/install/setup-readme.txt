安裝位置
AquaType 會安裝在 Program Files 資料夾中的「AquaType」（通常是 C:\Program Files\AquaType），這台電腦上的所有使用者都可以使用。安裝程式會把「AquaType 注音」加到執行安裝的這個帳號的鍵盤清單；其他帳號請在 Windows 設定的「時間與語言」，從中文（台灣）的語言選項加入鍵盤。每位使用者的設定存在登錄檔的 HKEY_CURRENT_USER\Software\AquaType，個人記憶存在各自使用者資料夾中的「.aquatype」資料夾。

移除 AquaType
在 Windows 設定的「應用程式」找到 AquaType，選「解除安裝」。移除時會問要不要一併刪除你的個人記憶、設定和記錄檔；預設保留，之後重新安裝會沿用。

授權條款
AquaType 由下列元件組成，各元件依其授權條款提供：

・文字服務與設定視窗：衍生自鼠鬚管（Squirrel，著作權屬於佛振及鼠鬚管貢獻者），依 GNU 通用公共授權條款第 3 版（GPL-3.0）提供。每個版本都會公開完整原始碼。
・引擎與解碼器：依 Apache License 2.0 提供。
・語言模型：依創用 CC 姓名標示-非商業性 4.0 國際（CC BY-NC 4.0）提供，僅限非商業用途。
・ONNX Runtime（Microsoft）：依 MIT License 提供。
・WebGPU 元件（ONNX Runtime 官方的 WebGPU plugin，連同它附帶的 D3D12 檔案，Microsoft）：依 MIT License 提供。
・DirectXShaderCompiler（Microsoft）：依 LLVM Release License（University of Illinois/NCSA）和 MIT License 提供。
・詞庫資料：取自小麥注音、教育部辭典（萌典）、sc-dictionary、Rime 地球拼音、pypinyin、jieba、CC-CEDICT、維基百科、ICU 等來源，依各來源的授權條款使用。其中 Rime 地球拼音依 GNU 較寬鬆公共授權條款第 3 版（LGPL-3.0）提供。

各授權條款的全文和完整出處說明，位於安裝後 AquaType 資料夾中的「licenses」。

免責聲明
本軟體依「現狀」提供，不附帶任何明示或默示的擔保，包括但不限於適售性及特定用途適用性的擔保。
