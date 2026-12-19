// Copyright (c) 2026, jayzen28. BSD 3-Clause License; see LICENSE.
// Derived in part from Yahoo! KeyKey (BSD); see THIRD_PARTY_NOTICES.md.
// KeyKey TSF: Text Services Framework front end for the Yahoo! KeyKey traditional bopomofo engine.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <stdarg.h>
#include <ole2.h>
#include <olectl.h>
#include <msctf.h>
#include <string>
#include <vector>
#include <algorithm>
#include "engine.h"
#include "compat.h"

// {7C1E3B52-9A64-4F0B-8E21-5D3A6B0F4C11}
static const CLSID CLSID_KeyKeyTSF = {0x7c1e3b52, 0x9a64, 0x4f0b, {0x8e, 0x21, 0x5d, 0x3a, 0x6b, 0x0f, 0x4c, 0x11}};
// {7C1E3B53-9A64-4F0B-8E21-5D3A6B0F4C11}
static const GUID GUID_KeyKeyProfile = {0x7c1e3b53, 0x9a64, 0x4f0b, {0x8e, 0x21, 0x5d, 0x3a, 0x6b, 0x0f, 0x4c, 0x11}};
// {7C1E3B54-9A64-4F0B-8E21-5D3A6B0F4C11}
static const GUID GUID_ShiftToggle = {0x7c1e3b54, 0x9a64, 0x4f0b, {0x8e, 0x21, 0x5d, 0x3a, 0x6b, 0x0f, 0x4c, 0x11}};
static const wchar_t kDescription[] = L"\x5947\x6469\x6CE8\x97F3 (TSF)";   // 奇摩注音 (TSF)
static const LANGID kLangId = MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_TRADITIONAL);
static const wchar_t kWndClass[] = L"KeyKeyTSFCandidateWindow";

static HINSTANCE g_hInst = nullptr;
static LONG g_dllRef = 0;
static KKData g_data;
static bool g_dataLoaded = false;
static CRITICAL_SECTION g_cs;

static void EnsureData() {
    EnterCriticalSection(&g_cs);
    if (!g_dataLoaded) {
        HRSRC r = FindResourceW(g_hInst, MAKEINTRESOURCEW(101), RT_RCDATA);
        if (r) {
            HGLOBAL h = LoadResource(g_hInst, r);
            const char* p = h ? (const char*)LockResource(h) : nullptr;
            if (p) g_data.load(p, SizeofResource(g_hInst, r));
        }
        g_dataLoaded = true;
    }
    LeaveCriticalSection(&g_cs);
}

static const wchar_t kRegKey[] = L"Software\\KeyKeyTSF";
static DWORD regGet(const wchar_t* name, DWORD def) {
    DWORD v = def, cb = sizeof(v), type = 0; HKEY hk;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRegKey, 0, KEY_READ, &hk) == ERROR_SUCCESS) {
        DWORD t; if (RegQueryValueExW(hk, name, nullptr, &type, (BYTE*)&t, &cb) == ERROR_SUCCESS && type == REG_DWORD) v = t;
        RegCloseKey(hk);
    }
    return v;
}
static void regSet(const wchar_t* name, DWORD v) {
    HKEY hk;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRegKey, 0, nullptr, 0, KEY_WRITE, nullptr, &hk, nullptr) == ERROR_SUCCESS) {
        RegSetValueExW(hk, name, 0, REG_DWORD, (const BYTE*)&v, sizeof(v));
        RegCloseKey(hk);
    }
}

// Diagnostic log: %LOCALAPPDATA%\KeyKeyTSF\kktsf.log (kept under 256 KB)
static void Log(const wchar_t* fmt, ...) {
    wchar_t dir[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", dir, MAX_PATH);
    if (!n || n >= MAX_PATH - 40) return;
    lstrcatW(dir, L"\\KeyKeyTSF");
    CreateDirectoryW(dir, nullptr);
    wchar_t path[MAX_PATH]; lstrcpyW(path, dir); lstrcatW(path, L"\\kktsf.log");
    HANDLE f = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    LARGE_INTEGER size;
    if (GetFileSizeEx(f, &size) && size.QuadPart > 256 * 1024) {
        CloseHandle(f);
        f = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (f == INVALID_HANDLE_VALUE) return;
    }
    wchar_t exe[MAX_PATH] = L"?"; GetModuleFileNameW(nullptr, exe, MAX_PATH);
    const wchar_t* base = exe; for (const wchar_t* p = exe; *p; p++) if (*p == L'\\') base = p + 1;
    SYSTEMTIME t; GetLocalTime(&t);
    wchar_t msg[600], line[800];
    va_list ap; va_start(ap, fmt); wvsprintfW(msg, fmt, ap); va_end(ap);
    wsprintfW(line, L"%04d-%02d-%02d %02d:%02d:%02d [%s %lu] %s\r\n", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, base, GetCurrentProcessId(), msg);
    char utf8[2400]; int len = WideCharToMultiByte(CP_UTF8, 0, line, -1, utf8, sizeof(utf8), nullptr, nullptr);
    DWORD w; if (len > 1) WriteFile(f, utf8, (DWORD)(len - 1), &w, nullptr);
    CloseHandle(f);
}

static std::wstring W(const ustr& s) { return std::wstring(s.begin(), s.end()); }

// ---------------------------------------------------------------- candidate window (Yahoo! KeyKey look)
class TextService;
class CandidateWindow {
public:
    explicit CandidateWindow(TextService* owner) : owner_(owner) {}
    ~CandidateWindow() { destroy(); }
    void show(const std::vector<std::wstring>& items, const std::wstring& prompt, bool numbered, int highlight,
              size_t page, size_t pages, const RECT& caret);
    void hide() { if (hwnd_) ShowWindow(hwnd_, SW_HIDE); }
    void destroy() {
        if (hwnd_) { DestroyWindow(hwnd_); hwnd_ = nullptr; }
        if (font_) { DeleteObject(font_); DeleteObject(keyFont_); DeleteObject(smallFont_); font_ = nullptr; }
    }
    static void registerClass();
private:
    static LRESULT CALLBACK wndProc(HWND h, UINT m, WPARAM w, LPARAM l);
    void paint(HDC dc);
    void ensure();
    TextService* owner_;
    HWND hwnd_ = nullptr;
    HFONT font_ = nullptr, keyFont_ = nullptr, smallFont_ = nullptr;
    std::vector<std::wstring> items_;
    std::wstring prompt_, pageText_;
    bool numbered_ = true;
    int highlight_ = -1, lineH_ = 20, width_ = 50, height_ = 40, dpi_ = 96;
    int px(int v) const { return MulDiv(v, dpi_, 96); }
};

// ---------------------------------------------------------------- symbol table window
class SymbolWindow {
public:
    explicit SymbolWindow(TextService* owner) : owner_(owner) {}
    ~SymbolWindow() { destroy(); }
    void toggle(const RECT& caret);
    void hide() { if (hwnd_) ShowWindow(hwnd_, SW_HIDE); }
    bool visible() const { return hwnd_ && IsWindowVisible(hwnd_); }
    void destroy() {
        if (hwnd_) { DestroyWindow(hwnd_); hwnd_ = nullptr; }
        if (listFont_) { DeleteObject(listFont_); listFont_ = nullptr; }
        if (symFont_) { DeleteObject(symFont_); symFont_ = nullptr; }
    }
private:
    static LRESULT CALLBACK wndProc(HWND h, UINT m, WPARAM w, LPARAM l);
    void paint(HDC dc);
    void ensure();
    int hitCategory(int x, int y) const;
    int hitSymbol(int x, int y) const;
    TextService* owner_;
    HWND hwnd_ = nullptr;
    HFONT listFont_ = nullptr, symFont_ = nullptr;
    int dpi_ = 96, category_ = 0, hoverCat_ = -1, hoverSym_ = -1, hoverPager_ = -1;
    bool tracking_ = false;
    int px(int v) const { return MulDiv(v, dpi_, 96); }
    int titleH() const { return px(22); }
    int rowH() const { return px(24); }
    int listW() const { return px(140); }
    int gridW() const { return px(440); }
    int gridH() const { return rowH() * (int)g_data.symbols.size(); }
    int width() const { return listW() + gridW() + px(12); }
    int height() const { return titleH() + gridH() + px(8); }
    int cell() const { return px(48); }
    int pagerH() const { return px(32); }
    int cols() const { return std::max(1, gridW() / cell()); }
    int rows() const { return std::max(1, (gridH() - pagerH()) / cell()); }
    int perPage() const { return cols() * rows(); }
    int pages() const { int n = (int)g_data.symbols[category_].second.size(); return std::max(1, (n + perPage() - 1) / perPage()); }
    void turn(int d) { int p = pages(); page_ = (page_ + d + p) % p; hoverSym_ = -1; if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE); }
    RECT pagerRect(int which) const {      // 0 = previous arrow, 1 = next arrow
        int cx = listW() + px(6) + gridW() / 2, top = titleH() + gridH() - pagerH() + px(4);
        RECT r; r.top = top; r.bottom = top + px(26);
        if (which == 0) { r.left = cx - px(80); r.right = cx - px(40); } else { r.left = cx + px(40); r.right = cx + px(80); }
        return r;
    }
    int page_ = 0;
    HFONT symFontFor(int size) {
        if (size != symFontSize_ || !symFont_) {
            if (symFont_) DeleteObject(symFont_);
            LOGFONTW lf; ZeroMemory(&lf, sizeof(lf));
            lf.lfCharSet = DEFAULT_CHARSET; lf.lfQuality = CLEARTYPE_QUALITY; lf.lfWeight = FW_BOLD;
            lf.lfHeight = -size; lstrcpyW(lf.lfFaceName, L"Microsoft JhengHei");
            symFont_ = CreateFontIndirectW(&lf); symFontSize_ = size;
        }
        return symFont_;
    }
    int symFontSize_ = 0;
};

// ---------------------------------------------------------------- status bar (Chinese/English, Traditional/Simplified, symbols)
class StatusBar {
public:
    explicit StatusBar(TextService* owner) : owner_(owner) {}
    ~StatusBar() { destroy(); }
    void show();
    void hide() { if (hwnd_) ShowWindow(hwnd_, SW_HIDE); }
    void refresh() { if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE); }
    bool rect(RECT* rc) const { return hwnd_ && GetWindowRect(hwnd_, rc); }
    void destroy() {
        if (hwnd_) { DestroyWindow(hwnd_); hwnd_ = nullptr; }
        if (font_) { DeleteObject(font_); font_ = nullptr; }
    }
private:
    static LRESULT CALLBACK wndProc(HWND h, UINT m, WPARAM w, LPARAM l);
    void paint(HDC dc);
    void ensure();
    int hit(int x) const;
    TextService* owner_;
    HWND hwnd_ = nullptr;
    HFONT font_ = nullptr;
    int dpi_ = 96, hover_ = -1;
    bool tracking_ = false, dragging_ = false;
    POINT dragOffset_ = {0, 0};
    int px(int v) const { return MulDiv(v, dpi_, 96); }
    int grip() const { return px(18); }
    int cellW(int i) const { return px(i == 2 ? 66 : 46); }
    int width() const { return grip() + cellW(0) + cellW(1) + cellW(2) + 2; }
    int height() const { return px(38); }
};

// ---------------------------------------------------------------- text service
class TextService : public ITfTextInputProcessorEx, public ITfThreadMgrEventSink, public ITfKeyEventSink, public ITfCompositionSink, public ITfThreadFocusSink {
public:
    TextService() : engine_(&g_data), candWin_(this), symWin_(this), bar_(this) { InterlockedIncrement(&g_dllRef); }
    virtual ~TextService() { InterlockedDecrement(&g_dllRef); }

    // IUnknown
    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) {
        if (!ppv) return E_INVALIDARG;
        *ppv = nullptr;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITfTextInputProcessor) || IsEqualIID(riid, IID_ITfTextInputProcessorEx))
            *ppv = static_cast<ITfTextInputProcessorEx*>(this);
        else if (IsEqualIID(riid, IID_ITfThreadMgrEventSink)) *ppv = static_cast<ITfThreadMgrEventSink*>(this);
        else if (IsEqualIID(riid, IID_ITfKeyEventSink)) *ppv = static_cast<ITfKeyEventSink*>(this);
        else if (IsEqualIID(riid, IID_ITfCompositionSink)) *ppv = static_cast<ITfCompositionSink*>(this);
        else if (IsEqualIID(riid, IID_ITfThreadFocusSink)) *ppv = static_cast<ITfThreadFocusSink*>(this);
        if (!*ppv) return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() { return InterlockedIncrement(&ref_); }
    STDMETHODIMP_(ULONG) Release() { LONG r = InterlockedDecrement(&ref_); if (!r) delete this; return r; }

    // ITfTextInputProcessor(Ex)
    STDMETHODIMP Activate(ITfThreadMgr* tm, TfClientId tid) { return ActivateEx(tm, tid, 0); }
    STDMETHODIMP ActivateEx(ITfThreadMgr* tm, TfClientId tid, DWORD) {
        EnsureData();
        chinese_ = true; keyLogs_ = 0;
        Log(L"activate (data %s)", g_data.bpmf.empty() ? L"MISSING" : L"ok");
        threadMgr_ = tm; threadMgr_->AddRef();
        clientId_ = tid;
        ITfSource* src = nullptr;
        if (SUCCEEDED(tm->QueryInterface(IID_ITfSource, (void**)&src))) {
            src->AdviseSink(IID_ITfThreadMgrEventSink, static_cast<ITfThreadMgrEventSink*>(this), &threadSinkCookie_);
            src->AdviseSink(IID_ITfThreadFocusSink, static_cast<ITfThreadFocusSink*>(this), &focusSinkCookie_);
            src->Release();
        }
        ITfKeystrokeMgr* ks = nullptr;
        if (SUCCEEDED(tm->QueryInterface(IID_ITfKeystrokeMgr, (void**)&ks))) {
            HRESULT hr = ks->AdviseKeyEventSink(tid, static_cast<ITfKeyEventSink*>(this), TRUE);
            if (FAILED(hr)) Log(L"AdviseKeyEventSink failed hr=0x%08lX", (unsigned long)hr);
            // Shift tap toggles Chinese/English. TSF itself detects a Shift press and release with nothing in between.
            TF_PRESERVEDKEY pk; pk.uVKey = VK_SHIFT; pk.uModifiers = TF_MOD_ON_KEYUP;
            static const wchar_t desc[] = L"Chinese/English";
            hr = ks->PreserveKey(tid, GUID_ShiftToggle, &pk, desc, (ULONG)lstrlenW(desc));
            if (FAILED(hr)) Log(L"PreserveKey(Shift) failed hr=0x%08lX", (unsigned long)hr);
            ks->Release();
        }
        engine_.reset();
        loadState();
        BOOL focused = FALSE;
        if (tm->IsThreadFocus(&focused) == S_OK && focused) bar_.show();
        return S_OK;
    }
    STDMETHODIMP Deactivate() {
        candWin_.destroy();
        symWin_.destroy();
        bar_.destroy();
        dropComposition();
        if (threadMgr_) {
            ITfKeystrokeMgr* ks = nullptr;
            if (SUCCEEDED(threadMgr_->QueryInterface(IID_ITfKeystrokeMgr, (void**)&ks))) {
                TF_PRESERVEDKEY pk; pk.uVKey = VK_SHIFT; pk.uModifiers = TF_MOD_ON_KEYUP;
                ks->UnpreserveKey(GUID_ShiftToggle, &pk);
                ks->UnadviseKeyEventSink(clientId_); ks->Release();
            }
            ITfSource* src = nullptr;
            if (threadSinkCookie_ != TF_INVALID_COOKIE && SUCCEEDED(threadMgr_->QueryInterface(IID_ITfSource, (void**)&src))) {
                src->UnadviseSink(threadSinkCookie_);
                if (focusSinkCookie_ != TF_INVALID_COOKIE) src->UnadviseSink(focusSinkCookie_);
                src->Release();
            }
            focusSinkCookie_ = TF_INVALID_COOKIE;
            threadSinkCookie_ = TF_INVALID_COOKIE;
            threadMgr_->Release(); threadMgr_ = nullptr;
        }
        clientId_ = TF_CLIENTID_NULL;
        engine_.reset();
        return S_OK;
    }

    // ITfThreadMgrEventSink
    STDMETHODIMP OnInitDocumentMgr(ITfDocumentMgr*) { return S_OK; }
    STDMETHODIMP OnUninitDocumentMgr(ITfDocumentMgr*) { return S_OK; }
    STDMETHODIMP OnSetFocus(ITfDocumentMgr*, ITfDocumentMgr*) { abandon(); return S_OK; }
    STDMETHODIMP OnPushContext(ITfContext*) { return S_OK; }
    STDMETHODIMP OnPopContext(ITfContext*) { return S_OK; }

    // ITfThreadFocusSink
    STDMETHODIMP OnSetThreadFocus() { loadState(); bar_.show(); return S_OK; }
    STDMETHODIMP OnKillThreadFocus() { abandon(); bar_.hide(); return S_OK; }

    // status bar actions
    bool isChinese() const { return chinese_; }
    bool isSimplified() const { return engine_.simplified; }
    void toggleMode() {
        chinese_ = !chinese_;
        clearComposition();
        setCompartment(GUID_COMPARTMENT_KEYBOARD_OPENCLOSE, chinese_ ? 1 : 0);   // keeps the system indicator in step
        Log(L"mode -> %s", chinese_ ? L"Chinese" : L"English");
        bar_.refresh();
    }
    void toggleSimplified() { engine_.simplified = !engine_.simplified; regSet(L"Simplified", engine_.simplified ? 1 : 0); bar_.refresh(); }
    void toggleSymbols() {
        RECT rc;
        if (!bar_.rect(&rc)) { POINT p; GetCursorPos(&p); rc.left = rc.right = p.x; rc.top = rc.bottom = p.y; }
        symWin_.toggle(rc);
    }

    // ITfKeyEventSink
    STDMETHODIMP OnSetFocus(BOOL fg) { if (!fg) abandon(); return S_OK; }
    STDMETHODIMP OnTestKeyDown(ITfContext* ctx, WPARAM w, LPARAM l, BOOL* eaten) {
        if (!eaten) return E_INVALIDARG;
        *eaten = FALSE;
        noteShift(w, l);
        if (isDisabled(ctx)) {
            if (keyLogs_ < 12 && w >= 'A' && w <= 'Z') { keyLogs_++; Log(L"key %c passed through: %s", (wchar_t)w, chinese_ ? L"field disables input methods" : L"English mode"); }
            return S_OK;
        }
        if (symbolKey(w, false)) { *eaten = TRUE; return S_OK; }
        KKEngine probe = engine_;                      // decide on a copy; state is unchanged
        *eaten = probe.handleKey(makeKey(w, l)) ? TRUE : FALSE;
        if (keyLogs_ < 12 && w >= 'A' && w <= 'Z') { keyLogs_++; Log(L"key %c -> %s", (wchar_t)w, *eaten ? L"handled" : L"passed through"); }
        return S_OK;
    }
    STDMETHODIMP OnKeyDown(ITfContext* ctx, WPARAM w, LPARAM l, BOOL* eaten) {
        if (!eaten) return E_INVALIDARG;
        *eaten = FALSE;
        noteShift(w, l);
        if (isDisabled(ctx)) return S_OK;
        if (symbolKey(w, true)) { *eaten = TRUE; return S_OK; }
        KKKey k = makeKey(w, l);
        bool wasIdle = engine_.idle();
        bool wasSimplified = engine_.simplified;
        bool r = engine_.handleKey(k);
        *eaten = r ? TRUE : FALSE;
        if (wasSimplified != engine_.simplified) { regSet(L"Simplified", engine_.simplified ? 1 : 0); bar_.refresh(); }
        if (engine_.beep) MessageBeep(MB_ICONWARNING);
        if (!r && wasIdle && engine_.idle()) { candWin_.hide(); return S_OK; }
        apply(ctx);
        return S_OK;
    }
    STDMETHODIMP OnTestKeyUp(ITfContext*, WPARAM, LPARAM, BOOL* eaten) { if (eaten) *eaten = FALSE; return S_OK; }
    STDMETHODIMP OnKeyUp(ITfContext*, WPARAM, LPARAM, BOOL* eaten) { if (eaten) *eaten = FALSE; return S_OK; }
    STDMETHODIMP OnPreservedKey(ITfContext*, REFGUID g, BOOL* eaten) {
        if (eaten) *eaten = FALSE;
        if (IsEqualGUID(g, GUID_ShiftToggle)) {
            if (eaten) *eaten = TRUE;
            // Shift was used together with another key (Shift + digit for associated phrases, Shift + , for punctuation):
            // the key was consumed by this input method, so TSF did not see it. Do not switch.
            DWORD now = GetTickCount();
            bool combo = shiftDownTick_ ? (shiftComboTick_ >= shiftDownTick_) : (now - shiftComboTick_ < 1500);
            if (shiftComboTick_ && combo) Log(L"Shift released after Shift+key: no switch");
            else toggleMode();
            shiftDownTick_ = 0;
        }
        return S_OK;
    }

    // ITfCompositionSink
    STDMETHODIMP OnCompositionTerminated(TfEditCookie, ITfComposition*) {
        dropComposition();
        engine_.reset();
        candWin_.hide();
        return S_OK;
    }

    void onCandidateClick(int index) {
        if (!threadMgr_) return;
        ITfDocumentMgr* dm = nullptr; ITfContext* ctx = nullptr;
        if (threadMgr_->GetFocus(&dm) == S_OK && dm) {
            if (dm->GetTop(&ctx) == S_OK && ctx) {
                if (engine_.selectOnPage((size_t)index)) apply(ctx);
                ctx->Release();
            }
            dm->Release();
        }
    }

    void onSymbolClick(const std::wstring& text) {
        if (!threadMgr_) return;
        ITfDocumentMgr* dm = nullptr; ITfContext* ctx = nullptr;
        if (threadMgr_->GetFocus(&dm) == S_OK && dm) {
            if (dm->GetTop(&ctx) == S_OK && ctx) {
                engine_.reset();
                engine_.commit = ustr(text.begin(), text.end());
                apply(ctx);
                ctx->Release();
            }
            dm->Release();
        }
    }

    HRESULT doEdit(TfEditCookie ec, ITfContext* ctx, const std::wstring& commit, const std::wstring& comp);

private:
    void apply(ITfContext* ctx);
    void loadState() {
        engine_.simplified = regGet(L"Simplified", 0) != 0;
        setCompartment(GUID_COMPARTMENT_KEYBOARD_OPENCLOSE, chinese_ ? 1 : 0);
        bar_.refresh();
    }
    void clearComposition() {
        bool had = !engine_.idle();
        engine_.reset(); candWin_.hide();
        if (!had || !threadMgr_) return;
        ITfDocumentMgr* dm = nullptr; ITfContext* ctx = nullptr;
        if (threadMgr_->GetFocus(&dm) == S_OK && dm) {
            if (dm->GetTop(&ctx) == S_OK && ctx) { apply(ctx); ctx->Release(); }
            dm->Release();
        }
    }
    void noteShift(WPARAM w, LPARAM l) {
        if (w == VK_SHIFT || w == VK_LSHIFT || w == VK_RSHIFT) { if (!(l & 0x40000000)) shiftDownTick_ = GetTickCount(); return; }
        if (GetKeyState(VK_SHIFT) & 0x8000) { shiftComboTick_ = GetTickCount(); if (!shiftComboTick_) shiftComboTick_ = 1; }
    }
    LONG getCompartment(REFGUID g, LONG def) {
        LONG result = def;
        ITfCompartmentMgr* cm = nullptr;
        if (threadMgr_ && SUCCEEDED(threadMgr_->QueryInterface(IID_ITfCompartmentMgr, (void**)&cm))) {
            ITfCompartment* c = nullptr;
            if (SUCCEEDED(cm->GetCompartment(g, &c))) {
                VARIANT v; VariantInit(&v);
                if (c->GetValue(&v) == S_OK && v.vt == VT_I4) result = v.lVal;
                VariantClear(&v);
                c->Release();
            }
            cm->Release();
        }
        return result;
    }
    void updateWindow();
    void dropComposition() { if (composition_) { composition_->Release(); composition_ = nullptr; } compositionCtx_ = nullptr; }
    void abandon() {
        bool had = !engine_.idle() || composition_;
        engine_.reset(); candWin_.hide(); symWin_.hide(); caretValid_ = false;
        if (had && composition_ && threadMgr_) {
            // finish the pending composition in its own document; if that is not possible, forget it so typing never stalls
            ITfDocumentMgr* dm = nullptr; ITfContext* ctx = nullptr; bool done = false;
            if (threadMgr_->GetFocus(&dm) == S_OK && dm) {
                if (dm->GetTop(&ctx) == S_OK && ctx) { if (ctx == compositionCtx_) { apply(ctx); done = true; } ctx->Release(); }
                dm->Release();
            }
            if (!done) dropComposition();
        }
    }

    // ` opens or closes the symbol table while nothing is being composed; Esc closes it.
    bool symbolKey(WPARAM w, bool act) {
        bool mods = (GetKeyState(VK_SHIFT) & 0x8000) || (GetKeyState(VK_CONTROL) & 0x8000) || (GetKeyState(VK_MENU) & 0x8000);
        if (w == VK_ESCAPE && symWin_.visible() && engine_.idle()) { if (act) symWin_.hide(); return true; }
        if (w != VK_OEM_3 || mods || (GetKeyState(VK_CAPITAL) & 1)) return false;
        if (!engine_.composition.empty() || (engine_.showingCandidates() && !engine_.isAssociated())) return false;
        if (act) {
            engine_.reset(); candWin_.hide();
            RECT rc = caret_;
            if (!caretValid_) {
                GUITHREADINFO gi; gi.cbSize = sizeof(gi);
                POINT p; GetCursorPos(&p);
                rc.left = rc.right = p.x; rc.top = rc.bottom = p.y;
                if (GetGUIThreadInfo(GetCurrentThreadId(), &gi) && gi.hwndCaret) {
                    POINT a = {gi.rcCaret.left, gi.rcCaret.bottom};
                    ClientToScreen(gi.hwndCaret, &a);
                    rc.left = rc.right = a.x; rc.top = rc.bottom = a.y;
                }
            }
            symWin_.toggle(rc);
        }
        return true;
    }

    // Keys pass through untouched in English mode or in fields where the application disables input methods.
    // The Chinese/English state is our own flag: applications sometimes close the system keyboard
    // compartment on their own (password fields, focus changes), which must not lock the user in English.
    bool isDisabled(ITfContext* ctx) {
        if (!ctx) return true;
        if (!chinese_) return true;
        bool disabled = false;
        ITfCompartmentMgr* cm = nullptr;
        if (SUCCEEDED(ctx->QueryInterface(IID_ITfCompartmentMgr, (void**)&cm))) {
            ITfCompartment* c = nullptr;
            if (SUCCEEDED(cm->GetCompartment(GUID_COMPARTMENT_KEYBOARD_DISABLED, &c))) {
                VARIANT v; VariantInit(&v);
                if (c->GetValue(&v) == S_OK && v.vt == VT_I4 && v.lVal) disabled = true;
                VariantClear(&v);
                c->Release();
            }
            cm->Release();
        }
        if (disabled && disabledLogs_ < 5) { disabledLogs_++; Log(L"input disabled by the application for this field"); }
        return disabled;
    }
    void setCompartment(REFGUID g, LONG value) {
        ITfCompartmentMgr* cm = nullptr;
        if (threadMgr_ && SUCCEEDED(threadMgr_->QueryInterface(IID_ITfCompartmentMgr, (void**)&cm))) {
            ITfCompartment* c = nullptr;
            if (SUCCEEDED(cm->GetCompartment(g, &c))) {
                VARIANT v; VariantInit(&v); v.vt = VT_I4; v.lVal = value;
                HRESULT hr = c->SetValue(clientId_, &v);
                if (FAILED(hr)) Log(L"compartment SetValue failed hr=0x%08lX", (unsigned long)hr);
                c->Release();
            }
            cm->Release();
        }
    }

    static KKKey makeKey(WPARAM w, LPARAM l) {
        KKKey k;
        UINT vk = (UINT)w;
        k.shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        k.ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        k.alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
        k.caps = (GetKeyState(VK_CAPITAL) & 1) != 0;
        static const char* shiftedDigits = ")!@#$%^&*(";
        char base = 0, sh = 0;
        if (vk >= 'A' && vk <= 'Z') { base = char(vk + 32); sh = char(vk); }
        else if (vk >= '0' && vk <= '9') { base = char(vk); sh = shiftedDigits[vk - '0']; }
        else switch (vk) {
            case VK_OEM_1: base = ';'; sh = ':'; break;
            case VK_OEM_PLUS: base = '='; sh = '+'; break;
            case VK_OEM_COMMA: base = ','; sh = '<'; break;
            case VK_OEM_MINUS: base = '-'; sh = '_'; break;
            case VK_OEM_PERIOD: base = '.'; sh = '>'; break;
            case VK_OEM_2: base = '/'; sh = '?'; break;
            case VK_OEM_3: base = '`'; sh = '~'; break;
            case VK_OEM_4: base = '['; sh = '{'; break;
            case VK_OEM_5: base = '\\'; sh = '|'; break;
            case VK_OEM_6: base = ']'; sh = '}'; break;
            case VK_OEM_7: base = '\''; sh = '"'; break;
            default: break;
        }
        if (base) { k.code = KC_CHAR; k.base = base; k.ch = k.shift ? sh : base; return k; }
        switch (vk) {
            case VK_SPACE: k.code = KC_SPACE; k.ch = k.base = ' '; break;
            case VK_BACK: k.code = KC_BACK; break;
            case VK_ESCAPE: k.code = KC_ESC; break;
            case VK_RETURN: k.code = KC_ENTER; break;
            case VK_PRIOR: k.code = KC_PGUP; break;
            case VK_NEXT: k.code = KC_PGDN; break;
            case VK_UP: k.code = KC_UP; break;
            case VK_DOWN: k.code = KC_DOWN; break;
            case VK_LEFT: k.code = KC_LEFT; break;
            case VK_RIGHT: k.code = KC_RIGHT; break;
            case VK_SHIFT: case VK_LSHIFT: case VK_RSHIFT: k.code = KC_SHIFT; break;
            default:
                k.code = KC_OTHER;
                if ((vk >= VK_NUMPAD0 && vk <= VK_DIVIDE)) k.numpad = true;
                break;
        }
        (void)l;
        return k;
    }

    LONG ref_ = 1;
    ITfThreadMgr* threadMgr_ = nullptr;
    TfClientId clientId_ = TF_CLIENTID_NULL;
    DWORD threadSinkCookie_ = TF_INVALID_COOKIE;
    ITfComposition* composition_ = nullptr;
    ITfContext* compositionCtx_ = nullptr;      // context the composition belongs to (not AddRef'd; identity only)
    KKEngine engine_;
    CandidateWindow candWin_;
    SymbolWindow symWin_;
    StatusBar bar_;
    DWORD focusSinkCookie_ = TF_INVALID_COOKIE;
    bool shiftAlone_ = false;
    bool chinese_ = true;
    int disabledLogs_ = 0;
    int keyLogs_ = 0;
    DWORD shiftDownTick_ = 0, shiftComboTick_ = 0;
    RECT caret_ = {0, 0, 0, 0};
    bool caretValid_ = false;
};

// ---------------------------------------------------------------- edit session
class EditSession : public ITfEditSession {
public:
    EditSession(TextService* ts, ITfContext* ctx, const std::wstring& commit, const std::wstring& comp)
        : ts_(ts), ctx_(ctx), commit_(commit), comp_(comp) { ts_->AddRef(); ctx_->AddRef(); }
    virtual ~EditSession() { ctx_->Release(); ts_->Release(); }
    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) {
        if (!ppv) return E_INVALIDARG;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITfEditSession)) { *ppv = static_cast<ITfEditSession*>(this); AddRef(); return S_OK; }
        *ppv = nullptr; return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() { return InterlockedIncrement(&ref_); }
    STDMETHODIMP_(ULONG) Release() { LONG r = InterlockedDecrement(&ref_); if (!r) delete this; return r; }
    STDMETHODIMP DoEditSession(TfEditCookie ec) { return ts_->doEdit(ec, ctx_, commit_, comp_); }
private:
    LONG ref_ = 1;
    TextService* ts_; ITfContext* ctx_;
    std::wstring commit_, comp_;
};

void TextService::apply(ITfContext* ctx) {
    std::wstring commit = W(engine_.commit), comp = W(engine_.composition);
    engine_.commit.clear();
    EditSession* es = new EditSession(this, ctx, commit, comp);
    HRESULT hr = E_FAIL;
    HRESULT r = ctx->RequestEditSession(clientId_, es, TF_ES_ASYNCDONTCARE | TF_ES_READWRITE, &hr);
    if (FAILED(r) || FAILED(hr)) Log(L"RequestEditSession failed r=0x%08lX hr=0x%08lX commit=%d comp=%d", (unsigned long)r, (unsigned long)hr, (int)commit.size(), (int)comp.size());
    es->Release();
}

static void collapseToEnd(TfEditCookie ec, ITfContext* ctx, ITfRange* range) {
    ITfRange* r = nullptr;
    if (SUCCEEDED(range->Clone(&r))) {
        r->Collapse(ec, TF_ANCHOR_END);
        TF_SELECTION sel; sel.range = r; sel.style.ase = TF_AE_NONE; sel.style.fInterimChar = FALSE;
        ctx->SetSelection(ec, 1, &sel);
        r->Release();
    }
}

HRESULT TextService::doEdit(TfEditCookie ec, ITfContext* ctx, const std::wstring& commit, const std::wstring& comp) {
    if (composition_ && compositionCtx_ != ctx) {
        Log(L"stale composition from another document dropped");
        dropComposition();
    }
    auto startComposition = [&]() -> bool {
        if (composition_) return true;
        bool ok = false;
        ITfInsertAtSelection* ias = nullptr; ITfContextComposition* cc = nullptr; ITfRange* range = nullptr;
        if (SUCCEEDED(ctx->QueryInterface(IID_ITfInsertAtSelection, (void**)&ias)) &&
            SUCCEEDED(ctx->QueryInterface(IID_ITfContextComposition, (void**)&cc)) &&
            SUCCEEDED(ias->InsertTextAtSelection(ec, TF_IAS_QUERYONLY, nullptr, 0, &range)) && range) {
            HRESULT hr = cc->StartComposition(ec, range, static_cast<ITfCompositionSink*>(this), &composition_);
            if (SUCCEEDED(hr) && composition_) { ok = true; compositionCtx_ = ctx; }
            else Log(L"StartComposition failed hr=0x%08lX", (unsigned long)hr);
        }
        if (range) range->Release();
        if (cc) cc->Release();
        if (ias) ias->Release();
        return ok;
    };
    auto setText = [&](const std::wstring& t) {
        ITfRange* r = nullptr;
        if (composition_ && SUCCEEDED(composition_->GetRange(&r)) && r) {
            HRESULT hr = r->SetText(ec, 0, t.c_str(), (LONG)t.size());
            if (FAILED(hr)) Log(L"SetText failed hr=0x%08lX", (unsigned long)hr);
            collapseToEnd(ec, ctx, r);
            r->Release();
        }
    };
    auto endComposition = [&]() {
        if (composition_) { ITfComposition* c = composition_; composition_ = nullptr; compositionCtx_ = nullptr; c->EndComposition(ec); c->Release(); }
    };

    if (!commit.empty()) {
        if (startComposition()) { setText(commit); endComposition(); }
    }
    if (!comp.empty()) {
        if (startComposition()) setText(comp);
    } else if (composition_) {
        setText(L"");
        endComposition();
    }

    // caret rectangle for the candidate window
    bool found = false;
    ITfContextView* view = nullptr;
    if (SUCCEEDED(ctx->GetActiveView(&view)) && view) {
        ITfRange* r = nullptr;
        if (composition_) composition_->GetRange(&r);
        if (!r) {
            TF_SELECTION sel; ULONG n = 0;
            if (ctx->GetSelection(ec, TF_DEFAULT_SELECTION, 1, &sel, &n) == S_OK && n == 1) r = sel.range;
        }
        if (r) {
            RECT rc; BOOL clipped = FALSE;
            if (view->GetTextExt(ec, r, &rc, &clipped) == S_OK && (rc.left || rc.top || rc.right || rc.bottom)) { caret_ = rc; caretValid_ = true; found = true; }
            r->Release();
        }
        if (!found && !caretValid_) {
            GUITHREADINFO gi; gi.cbSize = sizeof(gi);
            if (GetGUIThreadInfo(GetCurrentThreadId(), &gi) && gi.hwndCaret) {
                POINT a = {gi.rcCaret.left, gi.rcCaret.top}, b = {gi.rcCaret.right, gi.rcCaret.bottom};
                ClientToScreen(gi.hwndCaret, &a); ClientToScreen(gi.hwndCaret, &b);
                caret_.left = a.x; caret_.top = a.y; caret_.right = b.x; caret_.bottom = b.y; caretValid_ = true;
            }
        }
        view->Release();
    }
    updateWindow();
    return S_OK;
}

void TextService::updateWindow() {
    if (!engine_.showingCandidates()) { candWin_.hide(); return; }
    std::vector<std::wstring> items;
    for (auto& s : engine_.pageItems()) items.push_back(W(s));
    RECT rc = caret_;
    if (!caretValid_) {
        POINT p; GetCursorPos(&p);
        rc.left = rc.right = p.x; rc.top = rc.bottom = p.y;
    }
    bool ap = engine_.isAssociated();
    candWin_.show(items, ap ? L"SHIFT + \x6578\x5B57\x9375" : L"", true, ap ? -1 : 0, engine_.pageIndex(), engine_.pageCount(), rc);
}

// ---------------------------------------------------------------- candidate window implementation
void CandidateWindow::registerClass() {
    WNDCLASSEXW wc; ZeroMemory(&wc, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.style = CS_IME | CS_SAVEBITS;
    wc.lpfnWndProc = wndProc;
    wc.hInstance = g_hInst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = kWndClass;
    wc.cbWndExtra = sizeof(LONG_PTR);
    RegisterClassExW(&wc);
}

void CandidateWindow::ensure() {
    if (hwnd_) return;
    registerClass();
    hwnd_ = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kWndClass, L"", WS_POPUP,
                            0, 0, 50, 50, nullptr, nullptr, g_hInst, nullptr);
    if (!hwnd_) return;
    SetWindowLongPtrW(hwnd_, 0, (LONG_PTR)this);
    HDC dc = GetDC(hwnd_);
    dpi_ = GetDeviceCaps(dc, LOGPIXELSY);
    ReleaseDC(hwnd_, dc);
    LOGFONTW lf; ZeroMemory(&lf, sizeof(lf));
    lf.lfHeight = -MulDiv(12, dpi_, 72); lf.lfWeight = FW_BOLD; lf.lfCharSet = DEFAULT_CHARSET; lf.lfQuality = CLEARTYPE_QUALITY;
    lstrcpyW(lf.lfFaceName, L"Microsoft JhengHei");
    font_ = CreateFontIndirectW(&lf);
    lf.lfHeight = -MulDiv(8, dpi_, 72); lstrcpyW(lf.lfFaceName, L"Arial");
    keyFont_ = CreateFontIndirectW(&lf);
    lf.lfHeight = -MulDiv(7, dpi_, 72);
    smallFont_ = CreateFontIndirectW(&lf);
}

void CandidateWindow::show(const std::vector<std::wstring>& items, const std::wstring& prompt, bool numbered, int highlight,
                           size_t page, size_t pages, const RECT& caret) {
    ensure();
    if (!hwnd_) return;
    items_ = items; prompt_ = prompt; numbered_ = numbered; highlight_ = highlight;
    wchar_t buf[32]; wsprintfW(buf, L"(%d/%d)", (int)page + 1, (int)pages);
    pageText_ = buf;

    HDC dc = GetDC(hwnd_);
    HGDIOBJ old = SelectObject(dc, font_);
    TEXTMETRICW tm; GetTextMetricsW(dc, &tm);
    lineH_ = tm.tmHeight + tm.tmExternalLeading + px(2);
    int w = px(50);
    for (auto& s : items_) { SIZE sz; GetTextExtentPoint32W(dc, s.c_str(), (int)s.size(), &sz); w = std::max(w, (int)sz.cx + px(50)); }
    SelectObject(dc, smallFont_);
    if (!prompt_.empty()) { SIZE sz; GetTextExtentPoint32W(dc, prompt_.c_str(), (int)prompt_.size(), &sz); w = std::max(w, (int)sz.cx + px(30)); }
    SelectObject(dc, old);
    ReleaseDC(hwnd_, dc);
    width_ = w;
    height_ = lineH_ * 10 + px(20);          // nine rows plus the page indicator row, like the original

    HMONITOR mon = MonitorFromRect(&caret, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi; mi.cbSize = sizeof(mi); GetMonitorInfoW(mon, &mi);
    int x = caret.left, y = caret.bottom + px(4);
    if (y + height_ > mi.rcWork.bottom) y = caret.top - height_ - px(4);
    if (x + width_ > mi.rcWork.right) x = mi.rcWork.right - width_;
    if (x < mi.rcWork.left) x = mi.rcWork.left;
    if (y < mi.rcWork.top) y = mi.rcWork.top;
    SetWindowPos(hwnd_, HWND_TOPMOST, x, y, width_, height_, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(hwnd_, nullptr, FALSE);
    UpdateWindow(hwnd_);
}

static void fill(HDC dc, int l, int t, int r, int b, COLORREF c) {
    RECT rc = {l, t, r, b};
    SetBkColor(dc, c);
    ExtTextOutW(dc, 0, 0, ETO_OPAQUE, &rc, nullptr, 0, nullptr);
}

void CandidateWindow::paint(HDC target) {
    RECT cr; GetClientRect(hwnd_, &cr);
    HDC dc = CreateCompatibleDC(target);
    HBITMAP bmp = CreateCompatibleBitmap(target, cr.right, cr.bottom);
    HGDIOBJ oldBmp = SelectObject(dc, bmp);
    const COLORREF cBorder = RGB(149, 149, 149), cBack = RGB(0, 0, 0), cFore = RGB(255, 255, 255), cHi = RGB(140, 91, 156),
                   cIndicator = RGB(183, 183, 183), cKeyBack = RGB(154, 154, 154), cKeyFore = RGB(80, 80, 80), cKeyHi = RGB(234, 209, 239);
    fill(dc, 0, 0, cr.right, cr.bottom, cBorder);
    fill(dc, 1, 1, cr.right - 1, cr.bottom - 1, cBack);
    SetBkMode(dc, TRANSPARENT);
    int top = px(20);
    if (highlight_ >= 0 && highlight_ < (int)items_.size())
        fill(dc, px(5), top + highlight_ * lineH_, cr.right - px(5), top + (highlight_ + 1) * lineH_, cHi);

    HGDIOBJ oldFont = SelectObject(dc, smallFont_);
    if (!prompt_.empty()) {
        SIZE sz; GetTextExtentPoint32W(dc, prompt_.c_str(), (int)prompt_.size(), &sz);
        SetTextColor(dc, cIndicator);
        TextOutW(dc, (cr.right - sz.cx) / 2, px(5), prompt_.c_str(), (int)prompt_.size());
    }
    for (int i = 0; i < (int)items_.size(); i++) {
        int y = top + i * lineH_;
        if (numbered_) {
            int ky = y + (lineH_ - px(13)) / 2;
            HBRUSH br = CreateSolidBrush(i == highlight_ ? cKeyHi : cKeyBack);
            HGDIOBJ ob = SelectObject(dc, br); HGDIOBJ op = SelectObject(dc, GetStockObject(NULL_PEN));
            RoundRect(dc, px(10), ky, px(10) + px(13), ky + px(13), px(4), px(4));
            SelectObject(dc, op); SelectObject(dc, ob); DeleteObject(br);
            wchar_t key[2] = {wchar_t(L'1' + i), 0};
            SelectObject(dc, keyFont_);
            SetTextColor(dc, cKeyFore);
            RECT kr = {px(10), ky, px(10) + px(12), ky + px(12)};
            DrawTextW(dc, key, 1, &kr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        }
        SelectObject(dc, font_);
        SetTextColor(dc, cFore);
        TextOutW(dc, px(30), y + px(1), items_[i].c_str(), (int)items_[i].size());
    }
    SelectObject(dc, smallFont_);
    SIZE ps; GetTextExtentPoint32W(dc, pageText_.c_str(), (int)pageText_.size(), &ps);
    SetTextColor(dc, cIndicator);
    TextOutW(dc, cr.right - ps.cx - px(5), top + 9 * lineH_ + px(2), pageText_.c_str(), (int)pageText_.size());
    SelectObject(dc, oldFont);
    BitBlt(target, 0, 0, cr.right, cr.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, oldBmp);
    DeleteObject(bmp);
    DeleteDC(dc);
}

LRESULT CALLBACK CandidateWindow::wndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    CandidateWindow* self = (CandidateWindow*)GetWindowLongPtrW(h, 0);
    switch (m) {
        case WM_PAINT: {
            PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps);
            if (self) self->paint(dc);
            EndPaint(h, &ps);
            return 0;
        }
        case WM_ERASEBKGND: return 1;
        case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
        case WM_LBUTTONUP:
            if (self) {
                int y = (int)(short)HIWORD(l) - self->px(20);
                int i = y >= 0 ? y / self->lineH_ : -1;
                if (i >= 0 && i < (int)self->items_.size()) self->owner_->onCandidateClick(i);
            }
            return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

// ---------------------------------------------------------------- symbol table implementation
static const wchar_t kSymClass[] = L"KeyKeyTSFSymbolWindow";

void SymbolWindow::ensure() {
    if (hwnd_) return;
    WNDCLASSEXW wc; ZeroMemory(&wc, sizeof(wc));
    wc.cbSize = sizeof(wc); wc.style = CS_IME; wc.lpfnWndProc = wndProc; wc.hInstance = g_hInst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW); wc.lpszClassName = kSymClass; wc.cbWndExtra = sizeof(LONG_PTR);
    RegisterClassExW(&wc);
    hwnd_ = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kSymClass, L"", WS_POPUP,
                            0, 0, 100, 100, nullptr, nullptr, g_hInst, nullptr);
    if (!hwnd_) return;
    SetWindowLongPtrW(hwnd_, 0, (LONG_PTR)this);
    HDC dc = GetDC(hwnd_); dpi_ = GetDeviceCaps(dc, LOGPIXELSY); ReleaseDC(hwnd_, dc);
    LOGFONTW lf; ZeroMemory(&lf, sizeof(lf));
    lf.lfCharSet = DEFAULT_CHARSET; lf.lfQuality = CLEARTYPE_QUALITY; lstrcpyW(lf.lfFaceName, L"Microsoft JhengHei");
    lf.lfHeight = -MulDiv(10, dpi_, 72); lf.lfWeight = FW_NORMAL; listFont_ = CreateFontIndirectW(&lf);
}

void SymbolWindow::toggle(const RECT& caret) {
    ensure();
    if (!hwnd_ || g_data.symbols.empty()) return;
    if (IsWindowVisible(hwnd_)) { ShowWindow(hwnd_, SW_HIDE); return; }
    HMONITOR mon = MonitorFromRect(&caret, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi; mi.cbSize = sizeof(mi); GetMonitorInfoW(mon, &mi);
    int w = width(), h = height();
    int x = caret.left, y = caret.bottom + px(6);
    if (y + h > mi.rcWork.bottom) y = caret.top - h - px(6);
    if (x + w > mi.rcWork.right) x = mi.rcWork.right - w;
    if (x < mi.rcWork.left) x = mi.rcWork.left;
    if (y < mi.rcWork.top) y = mi.rcWork.top;
    hoverCat_ = hoverSym_ = -1;
    SetWindowPos(hwnd_, HWND_TOPMOST, x, y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

int SymbolWindow::hitCategory(int x, int y) const {
    if (x < 0 || x >= listW() || y < titleH()) return -1;
    int i = (y - titleH()) / rowH();
    return i < (int)g_data.symbols.size() ? i : -1;
}

int SymbolWindow::hitSymbol(int x, int y) const {
    int gx = x - listW() - px(6), gy = y - titleH() - px(2);
    if (gx < 0 || gy < 0 || gx >= cell() * cols() || gy >= cell() * rows()) return -1;
    int i = page_ * perPage() + (gy / cell()) * cols() + gx / cell();
    return i < (int)g_data.symbols[category_].second.size() ? i : -1;
}

void SymbolWindow::paint(HDC target) {
    RECT cr; GetClientRect(hwnd_, &cr);
    HDC dc = CreateCompatibleDC(target);
    HBITMAP bmp = CreateCompatibleBitmap(target, cr.right, cr.bottom);
    HGDIOBJ oldBmp = SelectObject(dc, bmp);
    const COLORREF cBorder = RGB(149, 149, 149), cBack = RGB(0, 0, 0), cFore = RGB(255, 255, 255), cHi = RGB(140, 91, 156),
                   cDim = RGB(183, 183, 183), cPanel = RGB(32, 32, 32), cHover = RGB(70, 70, 70);
    (void)cBorder;
    fill(dc, 0, 0, cr.right, cr.bottom, cHi);
    fill(dc, 2, 2, cr.right - 2, cr.bottom - 2, cBack);
    fill(dc, 1, 1, cr.right - 1, titleH(), cPanel);
    fill(dc, 1, titleH(), listW(), cr.bottom - 1, cPanel);
    SetBkMode(dc, TRANSPARENT);
    HGDIOBJ oldFont = SelectObject(dc, listFont_);
    SetTextColor(dc, cDim);
    static const wchar_t title[] = L"\x7B26\x865F\x8868";                                   // 符號表
    static const wchar_t hint[] = L"\x6309 ` \x6216 Esc \x95DC\x9589  \x00D7";              // 按 ` 或 Esc 關閉 ×
    RECT tr = {px(8), 1, cr.right - px(8), titleH()};
    DrawTextW(dc, title, -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    DrawTextW(dc, hint, -1, &tr, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    for (int i = 0; i < (int)g_data.symbols.size(); i++) {
        int y = titleH() + i * rowH();
        if (i == category_) fill(dc, 1, y, listW(), y + rowH(), cHi);
        else if (i == hoverCat_) fill(dc, 1, y, listW(), y + rowH(), cHover);
        std::wstring name = W(g_data.symbols[i].first);
        RECT r = {px(8), y, listW(), y + rowH()};
        SetTextColor(dc, i == category_ ? cFore : cDim);
        DrawTextW(dc, name.c_str(), (int)name.size(), &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    }
    int cs = cell(), nc = cols();
    SelectObject(dc, symFontFor(cs * 11 / 20));
    SetTextColor(dc, cFore);
    const std::vector<ustr>& syms = g_data.symbols[category_].second;
    int ox = listW() + px(6), oy = titleH() + px(2);
    int first = page_ * perPage(), last = std::min((int)syms.size(), first + perPage());
    for (int i = first; i < last; i++) {
        int k = i - first;
        int x = ox + (k % nc) * cs, y = oy + (k / nc) * cs;
        if (i == hoverSym_) fill(dc, x + 1, y + 1, x + cs - 1, y + cs - 1, cHi);
        std::wstring t = W(syms[i]);
        RECT r = {x, y, x + cs, y + cs};
        DrawTextW(dc, t.c_str(), (int)t.size(), &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }
    if (pages() > 1) {
        SelectObject(dc, listFont_);
        RECT a = pagerRect(0), b = pagerRect(1);
        fill(dc, a.left, a.top, a.right, a.bottom, hoverPager_ == 0 ? cHi : cPanel);
        fill(dc, b.left, b.top, b.right, b.bottom, hoverPager_ == 1 ? cHi : cPanel);
        SetTextColor(dc, cFore);
        DrawTextW(dc, L"\x25C0", 1, &a, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        DrawTextW(dc, L"\x25B6", 1, &b, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        wchar_t buf[32]; wsprintfW(buf, L"%d / %d", page_ + 1, pages());
        RECT m = {a.right, a.top, b.left, a.bottom};
        SetTextColor(dc, cDim);
        DrawTextW(dc, buf, -1, &m, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }
    SelectObject(dc, oldFont);
    BitBlt(target, 0, 0, cr.right, cr.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, oldBmp); DeleteObject(bmp); DeleteDC(dc);
}

LRESULT CALLBACK SymbolWindow::wndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    SymbolWindow* self = (SymbolWindow*)GetWindowLongPtrW(h, 0);
    int x = (int)(short)LOWORD(l), y = (int)(short)HIWORD(l);
    switch (m) {
        case WM_PAINT: {
            PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps);
            if (self) self->paint(dc);
            EndPaint(h, &ps);
            return 0;
        }
        case WM_ERASEBKGND: return 1;
        case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
        case WM_MOUSEMOVE:
            if (self) {
                if (!self->tracking_) { TRACKMOUSEEVENT t; t.cbSize = sizeof(t); t.dwFlags = TME_LEAVE; t.hwndTrack = h; t.dwHoverTime = 0; TrackMouseEvent(&t); self->tracking_ = true; }
                int c = self->hitCategory(x, y), s = self->hitSymbol(x, y), pg = -1;
                POINT pt = {x, y};
                if (self->pages() > 1) { RECT a = self->pagerRect(0), b = self->pagerRect(1); if (PtInRect(&a, pt)) pg = 0; else if (PtInRect(&b, pt)) pg = 1; }
                if (c != self->hoverCat_ || s != self->hoverSym_ || pg != self->hoverPager_) { self->hoverCat_ = c; self->hoverSym_ = s; self->hoverPager_ = pg; InvalidateRect(h, nullptr, FALSE); }
            }
            return 0;
        case WM_MOUSEWHEEL:
            if (self && self->pages() > 1) self->turn((short)HIWORD(w) > 0 ? -1 : 1);
            return 0;
        case WM_MOUSELEAVE:
            if (self) { self->tracking_ = false; self->hoverCat_ = self->hoverSym_ = self->hoverPager_ = -1; InvalidateRect(h, nullptr, FALSE); }
            return 0;
        case WM_LBUTTONDOWN:
            if (self) {
                RECT cr; GetClientRect(h, &cr);
                if (y < self->titleH()) { if (x > cr.right - self->px(30)) ShowWindow(h, SW_HIDE); return 0; }
                int c = self->hitCategory(x, y);
                if (c >= 0) { self->category_ = c; self->page_ = 0; self->hoverSym_ = -1; InvalidateRect(h, nullptr, FALSE); return 0; }
                if (self->pages() > 1) {
                    POINT pt = {x, y}; RECT a = self->pagerRect(0), b = self->pagerRect(1);
                    if (PtInRect(&a, pt)) { self->turn(-1); return 0; }
                    if (PtInRect(&b, pt)) { self->turn(1); return 0; }
                }
                int s = self->hitSymbol(x, y);
                if (s >= 0) self->owner_->onSymbolClick(W(g_data.symbols[self->category_].second[s]));
            }
            return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

// ---------------------------------------------------------------- status bar implementation
static const wchar_t kBarClass[] = L"KeyKeyTSFStatusBar";

void StatusBar::ensure() {
    if (hwnd_) return;
    WNDCLASSEXW wc; ZeroMemory(&wc, sizeof(wc));
    wc.cbSize = sizeof(wc); wc.style = CS_IME; wc.lpfnWndProc = wndProc; wc.hInstance = g_hInst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW); wc.lpszClassName = kBarClass; wc.cbWndExtra = sizeof(LONG_PTR);
    RegisterClassExW(&wc);
    hwnd_ = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kBarClass, L"", WS_POPUP,
                            0, 0, 100, 28, nullptr, nullptr, g_hInst, nullptr);
    if (!hwnd_) return;
    SetWindowLongPtrW(hwnd_, 0, (LONG_PTR)this);
    HDC dc = GetDC(hwnd_); dpi_ = GetDeviceCaps(dc, LOGPIXELSY); ReleaseDC(hwnd_, dc);
    LOGFONTW lf; ZeroMemory(&lf, sizeof(lf));
    lf.lfCharSet = DEFAULT_CHARSET; lf.lfQuality = CLEARTYPE_QUALITY; lstrcpyW(lf.lfFaceName, L"Microsoft JhengHei");
    lf.lfHeight = -MulDiv(13, dpi_, 72); lf.lfWeight = FW_BOLD; font_ = CreateFontIndirectW(&lf);
}

void StatusBar::show() {
    ensure();
    if (!hwnd_) return;
    RECT wa; SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    int x = (int)regGet(L"BarX", (DWORD)(wa.right - width() - px(160)));
    int y = (int)regGet(L"BarY", (DWORD)(wa.bottom - height() - px(8)));
    RECT want = {x, y, x + width(), y + height()};
    HMONITOR mon = MonitorFromRect(&want, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi; mi.cbSize = sizeof(mi); GetMonitorInfoW(mon, &mi);
    if (x + width() > mi.rcWork.right) x = mi.rcWork.right - width();
    if (y + height() > mi.rcWork.bottom) y = mi.rcWork.bottom - height();
    if (x < mi.rcWork.left) x = mi.rcWork.left;
    if (y < mi.rcWork.top) y = mi.rcWork.top;
    SetWindowPos(hwnd_, HWND_TOPMOST, x, y, width(), height(), SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

int StatusBar::hit(int x) const {
    int l = grip();
    for (int i = 0; i < 3; i++) { if (x >= l && x < l + cellW(i)) return i; l += cellW(i); }
    return -1;
}

void StatusBar::paint(HDC target) {
    RECT cr; GetClientRect(hwnd_, &cr);
    HDC dc = CreateCompatibleDC(target);
    HBITMAP bmp = CreateCompatibleBitmap(target, cr.right, cr.bottom);
    HGDIOBJ oldBmp = SelectObject(dc, bmp);
    const COLORREF cBorder = RGB(149, 149, 149), cBack = RGB(0, 0, 0), cFore = RGB(255, 255, 255), cHi = RGB(140, 91, 156), cDim = RGB(183, 183, 183);
    (void)cBorder; (void)cDim;
    fill(dc, 0, 0, cr.right, cr.bottom, cHi);                               // purple frame
    fill(dc, grip(), 2, cr.right - 2, cr.bottom - 2, cBack);
    for (int i = 0; i < 3; i++)                                             // drag grip on the purple edge
        fill(dc, px(5) + i * px(4), px(10), px(5) + i * px(4) + px(1), cr.bottom - px(10), cFore);
    bool chinese = owner_->isChinese();
    const wchar_t* labels[3] = { chinese ? L"\x4E2D" : L"\x82F1", owner_->isSimplified() ? L"\x7C21" : L"\x7E41", L"\x7B26\x865F" };
    SetBkMode(dc, TRANSPARENT);
    HGDIOBJ oldFont = SelectObject(dc, font_);
    int l = grip();
    for (int i = 0; i < 3; i++) {
        RECT r = {l, 2, l + cellW(i), cr.bottom - 2};
        if (i == hover_) fill(dc, r.left, r.top, r.right, r.bottom, RGB(90, 58, 100));
        if (i > 0) fill(dc, r.left, px(8), r.left + 1, cr.bottom - px(8), RGB(90, 90, 90));
        SetTextColor(dc, (i == 0 && !chinese) ? RGB(183, 183, 183) : cFore);
        DrawTextW(dc, labels[i], -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        l += cellW(i);
    }
    SelectObject(dc, oldFont);
    BitBlt(target, 0, 0, cr.right, cr.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, oldBmp); DeleteObject(bmp); DeleteDC(dc);
}

LRESULT CALLBACK StatusBar::wndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    StatusBar* self = (StatusBar*)GetWindowLongPtrW(h, 0);
    int x = (int)(short)LOWORD(l);
    switch (m) {
        case WM_PAINT: {
            PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps);
            if (self) self->paint(dc);
            EndPaint(h, &ps);
            return 0;
        }
        case WM_ERASEBKGND: return 1;
        case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
        case WM_SETCURSOR:
            if (self) {
                POINT p; GetCursorPos(&p); ScreenToClient(h, &p);
                SetCursor(LoadCursor(nullptr, (self->dragging_ || p.x < self->grip()) ? IDC_SIZEALL : IDC_ARROW));
                return TRUE;
            }
            break;
        case WM_LBUTTONDOWN:
            if (self) {
                if (x < self->grip()) {
                    POINT p; GetCursorPos(&p); RECT wr; GetWindowRect(h, &wr);
                    self->dragOffset_.x = p.x - wr.left; self->dragOffset_.y = p.y - wr.top;
                    self->dragging_ = true; SetCapture(h);
                } else {
                    int i = self->hit(x);
                    if (i == 0) self->owner_->toggleMode();
                    else if (i == 1) self->owner_->toggleSimplified();
                    else if (i == 2) self->owner_->toggleSymbols();
                }
            }
            return 0;
        case WM_MOUSEMOVE:
            if (self) {
                if (self->dragging_) {
                    POINT p; GetCursorPos(&p);
                    SetWindowPos(h, nullptr, p.x - self->dragOffset_.x, p.y - self->dragOffset_.y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
                    return 0;
                }
                if (!self->tracking_) { TRACKMOUSEEVENT t; t.cbSize = sizeof(t); t.dwFlags = TME_LEAVE; t.hwndTrack = h; t.dwHoverTime = 0; TrackMouseEvent(&t); self->tracking_ = true; }
                int i = x < self->grip() ? -1 : self->hit(x);
                if (i != self->hover_) { self->hover_ = i; InvalidateRect(h, nullptr, FALSE); }
            }
            return 0;
        case WM_LBUTTONUP:
        case WM_CAPTURECHANGED:
            if (self && self->dragging_) {
                self->dragging_ = false;
                if (m == WM_LBUTTONUP) ReleaseCapture();
                RECT wr; GetWindowRect(h, &wr);
                regSet(L"BarX", (DWORD)wr.left); regSet(L"BarY", (DWORD)wr.top);
            }
            return 0;
        case WM_MOUSELEAVE:
            if (self) { self->tracking_ = false; if (self->hover_ != -1) { self->hover_ = -1; InvalidateRect(h, nullptr, FALSE); } }
            return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

// ---------------------------------------------------------------- class factory and DLL exports
class ClassFactory : public IClassFactory {
public:
    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) {
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IClassFactory)) { *ppv = this; return S_OK; }
        *ppv = nullptr; return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() { return 2; }
    STDMETHODIMP_(ULONG) Release() { return 1; }
    STDMETHODIMP CreateInstance(IUnknown* outer, REFIID riid, void** ppv) {
        if (outer) return CLASS_E_NOAGGREGATION;
        TextService* ts = new TextService();
        HRESULT hr = ts->QueryInterface(riid, ppv);
        ts->Release();
        return hr;
    }
    STDMETHODIMP LockServer(BOOL lock) { if (lock) InterlockedIncrement(&g_dllRef); else InterlockedDecrement(&g_dllRef); return S_OK; }
};
static ClassFactory g_factory;

extern "C" BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) { g_hInst = h; InitializeCriticalSection(&g_cs); DisableThreadLibraryCalls(h); }
    else if (reason == DLL_PROCESS_DETACH) { UnregisterClassW(kWndClass, h); UnregisterClassW(L"KeyKeyTSFSymbolWindow", h); UnregisterClassW(L"KeyKeyTSFStatusBar", h); DeleteCriticalSection(&g_cs); }
    return TRUE;
}

STDAPI DllGetClassObject(REFCLSID clsid, REFIID riid, void** ppv) {
    if (!ppv) return E_INVALIDARG;
    *ppv = nullptr;
    if (!IsEqualCLSID(clsid, CLSID_KeyKeyTSF)) return CLASS_E_CLASSNOTAVAILABLE;
    return g_factory.QueryInterface(riid, ppv);
}

STDAPI DllCanUnloadNow() { return g_dllRef > 0 ? S_FALSE : S_OK; }

static const GUID* const kCategories[] = {
    &GUID_TFCAT_TIP_KEYBOARD, &GUID_TFCAT_TIPCAP_IMMERSIVESUPPORT, &GUID_TFCAT_TIPCAP_SYSTRAYSUPPORT,
    &GUID_TFCAT_TIPCAP_COMLESS, &GUID_TFCAT_TIPCAP_INPUTMODECOMPARTMENT,
};

static std::wstring clsidKey() {
    wchar_t g[64]; StringFromGUID2(CLSID_KeyKeyTSF, g, 64);
    return std::wstring(L"Software\\Classes\\CLSID\\") + g;
}

STDAPI DllRegisterServer() {
    wchar_t path[MAX_PATH]; GetModuleFileNameW(g_hInst, path, MAX_PATH);
    std::wstring key = clsidKey();
    HKEY hk, hs;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, key.c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &hk, nullptr) != ERROR_SUCCESS) return SELFREG_E_CLASS;
    RegSetValueExW(hk, nullptr, 0, REG_SZ, (const BYTE*)kDescription, sizeof(kDescription));
    if (RegCreateKeyExW(hk, L"InProcServer32", 0, nullptr, 0, KEY_WRITE, nullptr, &hs, nullptr) == ERROR_SUCCESS) {
        RegSetValueExW(hs, nullptr, 0, REG_SZ, (const BYTE*)path, (DWORD)((lstrlenW(path) + 1) * sizeof(wchar_t)));
        static const wchar_t tm[] = L"Apartment";
        RegSetValueExW(hs, L"ThreadingModel", 0, REG_SZ, (const BYTE*)tm, sizeof(tm));
        RegCloseKey(hs);
    }
    RegCloseKey(hk);

    HRESULT hr = CoInitialize(nullptr);
    bool uninit = SUCCEEDED(hr);
    ITfInputProcessorProfileMgr* pm = nullptr;
    hr = CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER, IID_ITfInputProcessorProfileMgr, (void**)&pm);
    if (SUCCEEDED(hr)) {
        hr = pm->RegisterProfile(CLSID_KeyKeyTSF, kLangId, GUID_KeyKeyProfile, kDescription, (ULONG)lstrlenW(kDescription),
                                 path, (ULONG)lstrlenW(path), 0, nullptr, 0, TRUE, 0);
        pm->Release();
    }
    if (SUCCEEDED(hr)) {
        ITfCategoryMgr* cm = nullptr;
        hr = CoCreateInstance(CLSID_TF_CategoryMgr, nullptr, CLSCTX_INPROC_SERVER, IID_ITfCategoryMgr, (void**)&cm);
        if (SUCCEEDED(hr)) {
            for (const GUID* g : kCategories) cm->RegisterCategory(CLSID_KeyKeyTSF, *g, CLSID_KeyKeyTSF);
            cm->Release();
        }
    }
    if (uninit) CoUninitialize();
    return SUCCEEDED(hr) ? S_OK : SELFREG_E_CLASS;
}

STDAPI DllUnregisterServer() {
    HRESULT hr = CoInitialize(nullptr);
    bool uninit = SUCCEEDED(hr);
    ITfCategoryMgr* cm = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_TF_CategoryMgr, nullptr, CLSCTX_INPROC_SERVER, IID_ITfCategoryMgr, (void**)&cm))) {
        for (const GUID* g : kCategories) cm->UnregisterCategory(CLSID_KeyKeyTSF, *g, CLSID_KeyKeyTSF);
        cm->Release();
    }
    ITfInputProcessorProfileMgr* pm = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER, IID_ITfInputProcessorProfileMgr, (void**)&pm))) {
        pm->UnregisterProfile(CLSID_KeyKeyTSF, kLangId, GUID_KeyKeyProfile, 0);
        pm->Release();
    }
    if (uninit) CoUninitialize();
    std::wstring key = clsidKey();
    RegDeleteKeyW(HKEY_LOCAL_MACHINE, (key + L"\\InProcServer32").c_str());
    RegDeleteKeyW(HKEY_LOCAL_MACHINE, key.c_str());
    return S_OK;
}
