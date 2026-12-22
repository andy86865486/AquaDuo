# AquaType Windows：單字的讀音

只打一個字時，候選字有三個來源：解碼模型（`G_DECODER_MODEL`）、詞庫（`G_NATIVE_AQDS`）和字表（`G_CHAR_TABLE`）。
這份文件講字表：一個字可以用哪些讀音打出來、排在哪裡。程式在 `windows/engine/engine.cpp` 的 `CharKeyIndex`
和 `Engine::respond`。

## 1. 字表

- **主要讀音**：`data/char_to_keys.json`，一個字一個讀音（Mac 版也用這個表）。
- **其他讀音**：Mac 由 librime 從 Rime 字典提供（`aquatype.extended` 匯入 Terra Pinyin 等）；Windows 沒有 librime，
  由引擎自己讀下面兩份資料，放在 `char_to_keys.json` 旁邊（`stage.ps1` 會複製）：
  1. `data/char_readings_tw.tsv`：台灣讀音表（見 §2）。
  2. `terra_pinyin.dict.yaml`：Terra Pinyin，大陸讀音，只給台灣讀音表沒有的字用。

語助詞的口語讀音（欸 ㄟˇ、耶 ㄧㄝˋ）另外在 `data/particles_tw.tsv`，見 [candidate-order.md](candidate-order.md)。候選的順序也在那一份。

引擎啟動時記錄：`[engine] other readings: 4250 (Taiwan's 3531, for 12801 characters; 1229 table readings Taiwan does not have sort after)`。

## 2. 台灣讀音表

`packaging/build_char_readings.py` 產生，規則照作者在 `packaging/build_rime_dicts.py` 選主要讀音的規則：

- 小麥注音 BPMFBase 有列的字：小麥注音的讀音，加上教育部《重編國語辭典修訂本》在小麥注音**沒有的音節**裡的讀音。
- 教育部沒有這個字、而 Terra Pinyin 和 pypinyin 都同意一個小麥注音完全沒給的音節時（唑：小麥注音 ㄕˋ，兩者都是
  zuo4），不採用小麥注音，這個字不列入（357 個字），改由 Terra Pinyin 讀。
- 按鍵從注音轉換，不用 BPMFBase 自己的按鍵欄（那一欄有錯，例如 公 ㄍㄨㄥ˙、夫 ㄈㄨ˙）。
- 結果：12,841 個字、15,143 個讀音。例：欸 ㄞ／ㄞˇ／ㄟˋ、和 ㄏㄜˊ／ㄏㄢˋ／ㄏㄜˋ／ㄏㄨㄛˋ…、期 ㄑㄧˊ／ㄐㄧ。

台灣讀音表有的字，**只用台灣讀音**，不用 Terra Pinyin 的大陸讀音（蒙 ㄇㄥˇ、曝 ㄅㄠˋ、血 ㄒㄩㄝˇ、欸 ㄝ 都不會從字表出來）。

### 不收的：教育部「同一個音節、不同聲調」的讀音（504 個）

- 94 個只是「又音」（教育部的解釋是「(一)之又音」）：期 ㄑㄧ、微 ㄨㄟ、究 ㄐㄧㄡ。作者刻意不收。
- 410 個是另一個意思，多半是文言破音：北 ㄅㄟˋ（違背）、女 ㄋㄩˋ、風 ㄈㄥˋ、先 ㄒㄧㄢˋ。收進來會讓常用字出現在
  別的音底下。
- 用得到的多半在詞裡（胡同 ㄊㄨㄥˋ、自個兒 ㄍㄜˇ），由詞庫提供。實際發現哪個字找不到，再個別加。

## 3. Terra Pinyin 的讀音（台灣讀音表沒有的字）

- 使用比例至少 5% 的讀音（低於這個大多是變調，一 yi2 1%）。
- 拼音用標準拼寫規則轉成注音鍵（`pinyin::keys`，跟 Rime 的 `pinyin_to_zhuyin` 一樣）。
- 以前用「只有一個讀音的字」投票決定拼音對應的按鍵：沒有這種字的音節整個被丟掉（109 個音節、153 個讀音），而且
  一兩個字就決定整個音節（頭 tou2 變成 ㄩˊ、哈 ha1 變成 ㄐㄧㄚ）。投票現在只做交叉檢查：某個音節有三個以上的字
  支持別的按鍵而且比較多，引擎會記錄（目前沒有）。

## 4. 排序

- 字依字頻分層（有排名的、模型認得的、其他），同一層裡依排名。
- 其他讀音如果比這個字的主要讀音少用（Terra Pinyin 的百分比；沒有同一個讀音時，借同音節別的聲調的百分比；都沒有
  就當最少用），排在「以這個音為主要讀音」的字後面。例：不 ㄈㄡˇ 排在 否 後面。

### 主要讀音是大陸讀音的字（1229 個）

`char_to_keys.json` 裡有 1229 個字（常用 3000 字裡 57 個）的主要讀音，不在台灣讀音表裡：期 ㄑㄧ、息 ㄒㄧ、微 ㄨㄟ、
企 ㄑㄧˇ、擊 ㄐㄧ。表不改（Mac 和 Python 測試也用），Windows 引擎把這些讀音排到後面，字還是打得到：

- 字表那一段：排在以這個音為主要讀音的字後面。
- 只打**一個音節**時，模型給的這些字也不採用模型的位置，改到字表那一段（`Engine::respond` 的 `from_model`）。
  打 ㄑㄧ：七 漆 妻 欺 在前，期 在後；打 ㄑㄧˊ：期 照模型排第一。
- 詞和句子是模型和詞庫的結果，不受影響（垃圾 打 ㄌㄚ ㄐㄧ 照樣第一）。個人記憶也照樣排最前面。

為什麼模型把它們排前面（2026-12-20 直接呼叫解碼器量測）：

| | 第 1 | 第一頁（前 9） |
|---|---|---|
| 這 57 個常用字，打大陸讀音 | 9% | 84% |
| 同一批字，打台灣讀音 | 9% | 86% |
| 對照：只有一個讀音的常用字，打錯聲調 | 2% | 16% |

模型兩種讀音都學了，而且遠高於聲調容錯；不同音節的也一樣（么 ㄇㄜ˙ 第 2、粘 ㄓㄢ 第 3、崖 ㄧㄚˊ 第 4），所以是
訓練資料用大陸讀音打過這些字（訓練程式不在 repo，轉換方式是推測）。再加上字頻：期 比 七 妻 欺 常見，沒有前文時
就排第一。1229 個字裡 85% 模型不會給，實際影響約 190 個字。

## 5. 跟 Mac 的差別

- Windows 的單字有台灣讀音（欸 ㄟˋ、和 ㄏㄢˋ、這 ㄓㄟˋ），Mac 的單字讀音來自 Terra Pinyin（含大陸讀音，沒有這些）。
- 上面 1229 個字，Windows 打大陸讀音時排在後面；Mac 照模型（打 ㄑㄧ 第一個是 期）。

## 6. 重新產生台灣讀音表

```
python packaging/build_char_readings.py --bpmfbase BPMFBase.txt --moedict dict-revised.json.xz
```

| 資料 | 來源 | 版本 | 授權 |
|---|---|---|---|
| BPMFBase.txt | https://github.com/openvanilla/McBopomofo `Source/Data/BPMFBase.txt` | f370963 | MIT |
| dict-revised.json.xz | https://github.com/g0v/moedict-data | a6dc997 | CC BY-ND 3.0 TW（教育部允許格式轉換） |
| Terra Pinyin | `packaging/payload/rime/terra_pinyin.dict.yaml` | | LGPL-3.0 |
| pypinyin | 0.55.0 | | MIT |

同樣的輸入重跑會產生一模一樣的檔案。`NOTICE.txt` 已列出小麥注音和教育部辭典。

## 7. 測試

`composer_test`：「other readings: Taiwan's」（欸 ㄟˋ、切、嚼、聽 ㄊㄧㄥˋ、和 ㄏㄢˋ、這 ㄓㄟˋ 從字表出來）、
「not the Mainland's」（欸 ㄝ、蒙 ㄇㄥˇ、啊 ㄧㄚ、台 ㄉㄞ 不會從字表出來）、「the Mainland's after」（打 ㄑㄧ 七 在 期
前面、ㄨㄟ 威 在 微 前面、ㄑㄧˊ 期 在第一頁）。
