// Copyright (c) 2026, jayzen28. BSD 3-Clause License; see LICENSE.
// Derived in part from Yahoo! KeyKey (BSD); see THIRD_PARTY_NOTICES.md.
#include "engine.h"
#include <cstring>

static const char* kKeys = "1qaz2wsxedcrfv5tgbyhnujm8ik,9ol.0p;/-3467";
static const char16_t* kSyms = u"ㄅㄆㄇㄈㄉㄊㄋㄌㄍㄎㄏㄐㄑㄒㄓㄔㄕㄖㄗㄘㄙㄧㄨㄩㄚㄛㄜㄝㄞㄟㄠㄡㄢㄣㄤㄥㄦˇˋˊ˙";

static int keyIndex(char c) { if (!c) return -1; const char* p = strchr(kKeys, c); return p ? int(p - kKeys) : -1; }
static int slotOf(int idx) { return idx < 21 ? 0 : idx < 24 ? 1 : idx < 37 ? 2 : 3; }

static bool utf8to16(const char* s, size_t n, ustr& out) {
    out.clear();
    for (size_t i = 0; i < n;) {
        unsigned char c = s[i]; unsigned cp; int l;
        if (c < 0x80) { cp = c; l = 1; } else if ((c >> 5) == 6) { cp = c & 31; l = 2; }
        else if ((c >> 4) == 14) { cp = c & 15; l = 3; } else { cp = c & 7; l = 4; }
        if (i + l > n) return false;
        for (int j = 1; j < l; j++) cp = (cp << 6) | (s[i + j] & 63);
        i += l;
        if (cp >= 0x10000) { cp -= 0x10000; out.push_back(char16_t(0xD800 + (cp >> 10))); out.push_back(char16_t(0xDC00 + (cp & 1023))); }
        else out.push_back(char16_t(cp));
    }
    return true;
}

static void split(const ustr& s, char16_t sep, std::vector<ustr>& v) {
    size_t a = 0;
    while (a <= s.size()) {
        size_t b = s.find(sep, a); if (b == ustr::npos) b = s.size();
        if (b > a) v.push_back(s.substr(a, b - a));
        a = b + 1;
    }
}

bool KKData::load(const char* p, size_t len) {
    const char* end = p + len;
    while (p < end) {
        const char* nl = (const char*)memchr(p, '\n', end - p); if (!nl) nl = end;
        const char* t1 = (const char*)memchr(p, '\t', nl - p);
        if (t1) {
            char type = *p;
            const char* k = t1 + 1;
            const char* t2 = (const char*)memchr(k, '\t', nl - k);
            if (type == 'T') {
                ustr v; utf8to16(k, nl - k, v);
                for (size_t i = 0; i + 1 < v.size(); i += 2) tc2sc[v[i]] = v[i + 1];
            } else if (t2) {
                std::string key(k, t2 - k); ustr v; utf8to16(t2 + 1, nl - t2 - 1, v);
                if (type == 'B') bpmf[key] = v;
                else if (type == 'P') split(v, u' ', punct[key]);
                else if (type == 'Y') { ustr name; utf8to16(key.data(), key.size(), name); std::vector<ustr> items; split(v, u' ', items); symbols.push_back(std::make_pair(name, items)); }
                else if (type == 'A') { ustr h; utf8to16(key.data(), key.size(), h); if (h.size() == 1) split(v, u',', assoc[h[0]]); }
            }
        }
        p = nl + 1;
    }
    return !bpmf.empty();
}

void KKEngine::reset() { clearReading(); closeCandidates(); composition.clear(); commit.clear(); beep = false; }

std::vector<ustr> KKEngine::pageItems() const {
    std::vector<ustr> v;
    for (size_t i = page_ * 9; i < cands_.size() && i < page_ * 9 + 9; i++) v.push_back(cands_[i]);
    return v;
}

bool KKEngine::combineKey(char c) {
    int i = keyIndex(c); if (i < 0) return false;
    slot_[slotOf(i)] = c; return true;
}

ustr KKEngine::composedReading() const {
    ustr s;
    for (int i = 0; i < 4; i++) if (slot_[i]) s.push_back(kSyms[keyIndex(slot_[i])]);
    return s;
}

std::string KKEngine::queryString() const {
    std::string s;
    for (int i = 0; i < 4; i++) if (slot_[i]) s.push_back(slot_[i]);
    return s;
}

ustr KKEngine::convert(const ustr& t) const {
    if (!simplified || !data_) return t;
    ustr r = t;
    for (auto& c : r) { auto it = data_->tc2sc.find(c); if (it != data_->tc2sc.end()) c = it->second; }
    return r;
}

void KKEngine::commitText(const ustr& t, bool allowAssociated) {
    commit += convert(t);
    composition.clear();
    closeCandidates();
    // OVAFAssociatedPhrase::handleDirectText: one committed character in U+3000..U+FF00, nothing being composed
    if (allowAssociated && t.size() == 1 && t[0] >= 0x3000 && t[0] <= 0xff00 && readingEmpty() && data_) {
        auto it = data_->assoc.find(t[0]);
        if (it != data_->assoc.end() && !it->second.empty()) { cands_ = it->second; candMode_ = 2; page_ = 0; }
    }
}

bool KKEngine::query(bool punctTable, const std::string& key) {
    std::vector<ustr> results;
    if (data_) {
        if (punctTable) { auto it = data_->punct.find(key); if (it != data_->punct.end()) results = it->second; }
        else { auto it = data_->bpmf.find(key); if (it != data_->bpmf.end()) for (char16_t c : it->second) results.push_back(ustr(1, c)); }
    }
    if (results.empty()) {
        if (readingEmpty()) return false;
        beep = true; return true;
    }
    if (results.size() == 1) { clearReading(); commitText(results[0], true); return true; }
    composition = results[0];
    cands_ = results; candMode_ = 1; page_ = 0;
    return true;
}

bool KKEngine::backspace() {
    if (readingEmpty()) {
        if (!composition.empty()) { composition.clear(); return true; }
        return false;
    }
    for (int i = 3; i >= 0; i--) if (slot_[i]) { slot_[i] = 0; break; }
    composition = composedReading();
    return true;
}

std::string KKEngine::findPunct(char c) const {
    if (!data_ || !c) return "";
    std::string a = std::string("_punctuation_Standard_") + c, b = std::string("_punctuation_") + c;
    if (data_->punct.count(a)) return a;
    if (data_->punct.count(b)) return b;
    return "";
}

bool KKEngine::selectOnPage(size_t i) {
    commit.clear(); beep = false;
    size_t idx = page_ * 9 + i;
    if (!candMode_ || idx >= cands_.size()) return false;
    ustr t = cands_[idx];
    if (candMode_ == 2) { closeCandidates(); commitText(t, false); }
    else { clearReading(); commitText(t, true); }
    return true;
}

bool KKEngine::handleKey(const KKKey& k) {
    commit.clear(); beep = false;
    if (k.code == KC_SHIFT) return false;

    // --- associated phrase panel (OVAFAssociatedPhraseContext::handleKey) ---
    if (candMode_ == 2) {
        if (k.code == KC_PGUP) { prevPage(); return true; }
        if (k.code == KC_PGDN || k.code == KC_SPACE) { nextPage(); return true; }
        bool absorb = false;
        static const char* shiftKeys = "!@#$%^&*(";
        const char* p = (k.shift && k.ch) ? strchr(shiftKeys, k.ch) : nullptr;
        if (p) {
            size_t i = size_t(p - shiftKeys);
            if (i >= pageItems().size()) { beep = true; closeCandidates(); }
            else { ustr t = cands_[page_ * 9 + i]; closeCandidates(); commitText(t, false); }
            absorb = true;
        } else closeCandidates();
        if (k.code == KC_ENTER || k.code == KC_ESC) absorb = true;
        if (absorb) return true;
    }

    // Simplified/Traditional toggle: Ctrl+Alt+S
    if (k.ctrl && k.alt && k.base == 's') { simplified = !simplified; return true; }

    if (candMode_ == 1) return candKey(k);
    return imeKey(k);
}

bool KKEngine::candKey(const KKKey& k) {
    if (k.ctrl || k.alt) return true;
    std::vector<ustr> items = pageItems();
    if (!k.shift && k.ch >= '1' && k.ch <= '9' && !k.numpad) {
        size_t i = size_t(k.ch - '1');
        if (i < items.size()) { clearReading(); commitText(items[i], true); } else beep = true;
        return true;
    }
    if (k.code == KC_PGDN || k.code == KC_DOWN || k.code == KC_SPACE || k.ch == '>') { nextPage(); return true; }
    if (k.code == KC_PGUP || k.code == KC_UP || k.ch == '<') { prevPage(); return true; }
    if (k.code == KC_ENTER) { clearReading(); commitText(items[0], true); return true; }
    if (k.code == KC_ESC) { closeCandidates(); clearReading(); composition.clear(); return true; }
    // candidateNonPanelKeyReceived
    if (k.code == KC_BACK) {
        closeCandidates();
        if (readingEmpty()) composition.clear(); else backspace();
        return true;
    }
    if (!k.caps && !k.numpad) {
        if (!k.shift && keyIndex(k.ch) >= 0) {
            ustr cur = items[0];
            clearReading();
            combineKey(k.ch);                // reading is non-empty now, so no associated phrases
            commitText(cur, true);
            composition = composedReading();
            return true;
        }
        std::string pk = findPunct(k.ch);
        if (!pk.empty()) {
            ustr cur = items[0];
            clearReading();
            commitText(cur, false);
            query(true, pk);
            return true;
        }
    }
    beep = true;
    return true;
}

bool KKEngine::imeKey(const KKKey& k) {
    bool empty = readingEmpty();
    if (k.ctrl && k.alt && empty && k.base) return query(true, std::string("_ctrl_opt_") + k.base);
    if (k.ctrl && !k.alt && empty && (k.base == '0' || k.base == '1')) return query(true, "_punctuation_list");
    if (k.ctrl || k.alt || k.numpad) { if (empty) return false; beep = true; return true; }
    if (!k.ch && k.code != KC_SPACE && empty) return false;

    bool alpha = (k.base >= 'a' && k.base <= 'z');
    if (k.code == KC_CHAR && (k.caps || (k.shift && alpha))) {
        clearReading(); composition.clear();
        char c = k.ch;
        if (alpha) c = (k.caps && !k.shift) ? char(k.base - 32) : k.base;   // Caps Lock: uppercase; Caps Lock + Shift: lowercase
        commitText(ustr(1, char16_t(c)), false);
        return true;
    }

    if (k.code == KC_SPACE || k.code == KC_ENTER) {
        if (empty) {
            if (k.code == KC_SPACE) { commitText(u" ", false); return true; }
            return false;
        }
        return query(false, queryString());
    }
    if (k.code == KC_ESC) { if (empty) return false; clearReading(); composition.clear(); return true; }
    if (k.code == KC_BACK) return backspace();
    if (k.code != KC_CHAR) { if (empty) return false; beep = true; return true; }

    if (!k.shift && keyIndex(k.ch) >= 0) {
        combineKey(k.ch);
        composition = composedReading();
        if (slot_[3]) return query(false, queryString());
        return true;
    }
    if (!empty) { beep = true; return true; }
    std::string pk = findPunct(k.ch);
    if (!pk.empty()) return query(true, pk);
    commitText(ustr(1, char16_t(k.ch)), false);
    return true;
}
