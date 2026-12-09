// Small helpers that scout.cpp and scout_draw.cpp share.
// Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE).
#pragma once

#include <cstring>
#include <string>

// The filter operators: the sign the core takes, the sign the filter row shows, and the words of its menu. In the
// order of the core's operators (OP_EQ to OP_HAS).
static const struct {
    const char *sign, *shown, *words;
} OPS[] = {{"=", "is", "is"},
           {"!=", "is not", "is not"},
           {"<", "<", "less than"},
           {"<=", "\xE2\x89\xA4", "at most"},
           {">", ">", "more than"},
           {">=", "\xE2\x89\xA5", "at least"},
           {"~", "has", "contains"}};
static const int OP_COUNT = (int)(sizeof OPS / sizeof *OPS);

static const char *const KIND_TITLES[] = {"Players", "Staff", "Teams"};
static const char *const KIND_ROWS[] = {"players", "staff", "teams"};
// The window's usual columns of each kind. The core's "default" set stays for the command line. A file with no
// contracts (a database) shows the staff record's wage in place of the contract's (ScoutApp::usual_columns).
static const char *const USUAL_COLUMNS[] = {"name,age,nation,club,current_ability,potential_ability,value,contract.wage",
                                            "name,age,nation,club,current_ability,potential_ability,contract.wage",
                                            "name,nation,division,reputation"};

inline std::string base_name(const std::string &path) {
    std::string p = path;
    while (p.size() > 1 && (p.back() == '/' || p.back() == '\\'))
        p.pop_back();
    size_t cut = p.find_last_of("/\\");
    return cut == std::string::npos ? p : p.substr(cut + 1);
}

inline std::string folder_of(const std::string &path) {
    size_t cut = path.find_last_of("/\\");
    return cut == std::string::npos ? std::string() : path.substr(0, cut == 0 ? 1 : cut);
}

inline bool ends_with_nocase(const std::string &s, const char *end) {
    size_t m = std::strlen(end);
    if (s.size() < m)
        return false;
    for (size_t i = 0; i < m; i++) {
        char a = s[s.size() - m + i], b = end[i];
        if ((a >= 'A' && a <= 'Z' ? a + 32 : a) != (b >= 'A' && b <= 'Z' ? b + 32 : b))
            return false;
    }
    return true;
}

inline std::string trim(const char *s) {
    std::string t = s;
    while (!t.empty() && (t.back() == ' ' || t.back() == '\t' || t.back() == '\n' || t.back() == '\r'))
        t.pop_back();
    size_t i = 0;
    while (i < t.size() && (t[i] == ' ' || t[i] == '\t'))
        i++;
    return t.substr(i);
}

// 59377 gives "59,377".
inline std::string thousands(long n) {
    std::string digits = std::to_string(n < 0 ? -n : n), out;
    for (size_t i = 0; i < digits.size(); i++) {
        if (i && (digits.size() - i) % 3 == 0)
            out += ',';
        out += digits[i];
    }
    return (n < 0 ? "-" : "") + out;
}
