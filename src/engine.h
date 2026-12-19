// Copyright (c) 2026, jayzen28. BSD 3-Clause License; see LICENSE.
// Engine: Traditional Bopomofo logic ported from Yahoo! KeyKey (BSD licence)
//   OVIMTraditionalMandarin.cpp, OVAFAssociatedPhrase.cpp, OVOFHanConvert
#pragma once
#include <string>
#include <vector>
#include <unordered_map>

typedef std::u16string ustr;

struct KKData {
    std::unordered_map<std::string, ustr> bpmf;                    // key sequence -> candidate chars
    std::unordered_map<std::string, std::vector<ustr>> punct;      // punctuation key -> candidates
    std::unordered_map<char16_t, std::vector<ustr>> assoc;         // head char -> phrases
    std::unordered_map<char16_t, char16_t> tc2sc;
    std::vector<std::pair<ustr, std::vector<ustr>>> symbols;       // symbol table: category name -> symbols
    bool load(const char* utf8, size_t len);
};

enum KKCode { KC_CHAR = 0, KC_BACK, KC_ESC, KC_ENTER, KC_SPACE, KC_PGUP, KC_PGDN, KC_UP, KC_DOWN, KC_LEFT, KC_RIGHT, KC_SHIFT, KC_OTHER };

struct KKKey {
    KKCode code = KC_OTHER;
    char ch = 0;        // ASCII produced on a US keyboard (shift applied), 0 if none
    char base = 0;      // unshifted ASCII of the key
    bool shift = false, ctrl = false, alt = false, caps = false, numpad = false;
};

class KKEngine {
public:
    explicit KKEngine(const KKData* d = nullptr) : data_(d) {}
    void setData(const KKData* d) { data_ = d; }
    bool handleKey(const KKKey& k);     // returns true when the key is consumed
    bool selectOnPage(size_t i);        // mouse click on visible item i
    void reset();

    // results of the last handleKey
    ustr commit;
    bool beep = false;

    // persistent display state
    ustr composition;                   // inline text (reading, or first candidate)
    bool showingCandidates() const { return candMode_ != 0; }
    bool isAssociated() const { return candMode_ == 2; }
    std::vector<ustr> pageItems() const;
    size_t pageIndex() const { return page_; }
    size_t pageCount() const { return cands_.empty() ? 0 : (cands_.size() + 8) / 9; }
    bool simplified = false;
    bool idle() const { return composition.empty() && candMode_ == 0; }

private:
    const KKData* data_;
    char slot_[4] = {0, 0, 0, 0};       // consonant, medial, vowel, tone (as keys)
    std::vector<ustr> cands_;
    int candMode_ = 0;                  // 0 none, 1 character/punctuation list, 2 associated phrases
    size_t page_ = 0;

    bool readingEmpty() const { return !slot_[0] && !slot_[1] && !slot_[2] && !slot_[3]; }
    void clearReading() { slot_[0] = slot_[1] = slot_[2] = slot_[3] = 0; }
    bool combineKey(char c);
    ustr composedReading() const;
    std::string queryString() const;
    bool query(bool punctTable, const std::string& key);
    void commitText(const ustr& t, bool allowAssociated);
    void closeCandidates() { cands_.clear(); candMode_ = 0; page_ = 0; }
    bool imeKey(const KKKey& k);
    bool candKey(const KKKey& k);
    bool backspace();
    std::string findPunct(char c) const;
    void nextPage() { if (pageCount()) page_ = (page_ + 1) % pageCount(); }
    void prevPage() { if (pageCount()) page_ = (page_ + pageCount() - 1) % pageCount(); }
    ustr convert(const ustr& t) const;
};
