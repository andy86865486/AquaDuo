# Inno Setup 的正體中文語言檔

`ChineseTraditional.isl`：安裝精靈（`../AquaType.iss`）的正體中文介面，Inno Setup 自己的按鈕和標題用它。

- 來源：Inno Setup 官方原始碼庫 `jrsoftware/issrc` 的 `Files/Languages/ChineseTraditional.isl`，commit
  `72a1cb3303bf496058803e7cb78443f4ff0d5a6a`（2026-12-19，「Follow the Microsoft Traditional Chinese style guide」）。
  2026-12-21 下載。
  - 這一版是 Inno Setup 列為官方（Official）的翻譯，維護者 GoneTone，標示 6.5.0+，訊息跟 6.7.3 的 `Default.isl` 一致。
  - Inno Setup 6.7.3 的安裝包沒附正體中文；6.7.3 那個標籤裡的是 `Unofficial/` 下較舊的 6.1.0+ 版，缺 6.2 以後的訊息，
    所以不用它。
- SHA256：`368a84923b6af835d89ba36e04d1e6a667b2b6afd25f09f243703b337018f6ab`
- 授權：跟 Inno Setup 相同（`https://jrsoftware.org/files/is/license.txt`），可以自由使用和散布，保留檔頭的署名。
- 換新版時：從同一個路徑下載，用 Inno Setup 編譯一次，確認 `ISCC` 沒有語言檔的警告，再更新這裡的 commit 和 SHA256。
