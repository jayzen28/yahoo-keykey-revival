# Yahoo! KeyKey Revival — 奇摩注音（TSF 版）

以 Yahoo! 奇摩輸入法（KeyKey）開源原始碼為基礎，重新實作的 Windows 傳統注音輸入法。

原版 KeyKey 使用舊式 IMM32 介面，在新版 Chrome、LINE、Electron 應用程式中常出現無法輸入、選字窗跑到螢幕左上角等問題。本專案保留 KeyKey 的打字規則、字表順序與選字窗外觀，改用 Windows 的 Text Services Framework（TSF）介面實作。

> 本專案為非官方作品，與 Yahoo! Inc. 及奇摩無任何關聯，亦未獲其背書。

## 功能

- **傳統注音**：逐字選字，標準（大千）鍵盤排列，數字鍵 1～9 選字；同音字順序沿用 KeyKey 字表
- **聯想詞**：送出一個字後提示聯想詞，`Shift + 數字` 選取，選完即結束；空白鍵 / PageDown 翻頁，Enter / Esc 關閉
- **全形標點**：`Shift + ,` →「，」、`Shift + .` →「。」、`'` →「、」等，對應 KeyKey 標點表；`Ctrl + 1` 開啟標點清單
- **符號表**：22 類、超過 1,000 個符號，可分頁；由狀態列或 `` ` `` 鍵開啟
- **狀態列**：中／英、繁／簡切換與符號表按鈕，可拖曳移動，位置會記住
- **Shift 切換中英**：單按 Shift 放開即切換
- **簡繁轉換**：狀態列或 `Ctrl + Alt + S`

## 系統需求

- Windows 10 / 11（x64；同時提供 32 位元元件給 32 位元應用程式）
- 編譯需要 Visual Studio 2022 或 Build Tools for Visual Studio（「使用 C++ 的桌面開發」）

## 安裝

1. 下載或 clone 本儲存庫
2. 執行 `install.bat`：先編譯，再以系統管理員權限安裝到 `C:\Program Files\KeyKeyTSF`，並加入目前使用者的中文（繁體）鍵盤清單
3. 重新開啟要輸入的應用程式，按 `Win + 空白鍵` 切換到「奇摩注音 (TSF)」

移除：執行 `uninstall.bat`。

設定（中英狀態、繁簡、狀態列位置）存放於 `HKEY_CURRENT_USER\Software\KeyKeyTSF`。

## 專案結構

| 路徑 | 內容 |
|---|---|
| `src/engine.*` | 輸入引擎：注音組字、選字、聯想詞、標點、簡繁轉換（不依賴 Windows，可在其他平台編譯測試） |
| `src/tsf.cpp` | TSF 介面、選字窗、符號表、狀態列、COM 註冊 |
| `src/data.txt` | 字表、標點、聯想詞、符號、簡繁對照（由 `tools/gendata.py` 產生，編譯時內嵌於 DLL） |
| `tools/gendata.py` | 從 KeyKey 與小麥注音原始資料產生 `src/data.txt` |
| `tools/engine_test.cpp` | 輸入引擎的命令列測試程式 |

### 重新產生資料

```
python3 tools/gendata.py <YahooKeyKey-Source 目錄> <McBopomofo 目錄>
```

### 測試輸入引擎（任何平台）

```
g++ -std=c++17 -o engine_test tools/engine_test.cpp src/engine.cpp
./engine_test 'qo41{S1}'
```

## 與原版 KeyKey 的差異

- 僅實作傳統注音模式，未包含智慧注音、一點通、自訂詞彙與偏好設定程式
- KeyKey 未公開聯想詞詞庫，聯想詞改用小麥注音（McBopomofo）的開源詞庫，內容與原版不同
- 符號表在 KeyKey 原有分類之外增加了箭頭、數字序號、單位貨幣、星座天文、圈字符號等分類
- `` ` `` 鍵用於開關符號表（原版為輸入「‘」）

## 授權

本專案以 BSD 3-Clause 授權釋出，詳見 [LICENSE](LICENSE)。衍生自 Yahoo! KeyKey（BSD）與 McBopomofo（MIT）的部分，其授權聲明見 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。
