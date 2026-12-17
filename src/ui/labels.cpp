// See labels.h.
// Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE).
#include "labels.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

// Labels that are not the schema name in words. The four attribute names are the game's own (the profile screen).
static const struct {
    const char *name, *label;
} LABELS[] = {
    {"potential_ability", "Potential"},
    {"current_reputation", "Reputation"},
    {"home_reputation", "Home reputation"},
    {"world_reputation", "World reputation"},
    {"vision", "Creativity"},
    {"movement", "Off the ball"},
    {"leadership", "Influence"},
    {"free_kicks", "Set pieces"},
    {"club_job", "Job at club"},
    {"nation2", "Second nation"},
    {"contract_end", "Record contract end"},
    {"wage", "Record wage"},
    {"date_joined", "Joined"},
    {"born", "Born"},
    {"national_club", "National team"},
    {"national_job", "National team job"},
    {"non_player", "Staff record"},
    {"prefs", "Preferences"},
};

// Labels of paths into the person's contract (contract.dat). The wage and contract dates the game shows are the
// contract's; the staff record's wage and contract_end are copies that the game does not show.
static const struct {
    const char *name, *label;
} PATH_LABELS[] = {
    {"contract.wage", "Wage"},
    {"contract.end_date", "Contract ends"},
    {"contract.start_date", "Contract started"},
    {"contract.type", "Contract type"},
    {"contract.club", "Contract club"},
    {"contract.release_clause", "Release clause"},
    {"contract.release_clause_fee", "Clause fee"},
    {"contract.clauses", "Release clauses"},
    {"contract.signing_on_fee", "Signing-on fee"},
    {"contract.goal_bonus", "Goal bonus"},
    {"contract.assist_bonus", "Assist bonus"},
    {"contract.clean_sheet_bonus", "Clean sheet bonus"},
    {"contract.clause_non_promotion", "Non-promotion clause"},
    {"contract.clause_minimum_fee", "Minimum fee clause"},
    {"contract.clause_non_playing", "Non-playing clause"},
    {"contract.clause_relegation", "Relegation clause"},
    {"contract.clause_manager_job", "Manager job clause"},
    {"contract.transfer_listed", "Transfer listed"},
    {"contract.loan_listed", "Loan listed"},
    {"contract.happiness", "Contract happiness"},
    {"contract.leaving_on_free", "Leaving on a free"},
    {"loan.club", "Loan club"},
    {"loan.wage", "Loan wage"},
    {"loan.start_date", "Loan started"},
    {"loan.end_date", "Loan ends"},
};

// Raw flag bytes of a contract: their bits have names in other columns, so they are hidden with the unknown fields.
static const char *const RAW_FLAGS[] = {"contract.type_and_flags", "contract.transfer_status",
                                        "contract.squad_status_and_fluency", "contract.event_flags",
                                        "contract.grievance_flags", "loan.type_and_flags", nullptr};

// What each path means, as TIPS below does for a field.
static const struct {
    const char *name, *tip;
} PATH_TIPS[] = {
    {"contract.wage", "Wage a week in pounds, from the contract. The game shows this one."},
    {"contract.end_date", "Date the contract ends"},
    {"contract.start_date", "Date the contract started"},
    {"contract.type", "Rolling, normal, expired, free, trial or loan"},
    {"contract.club", "Club that holds the contract"},
    {"contract.release_clause", "Fee at which a release clause in the contract lets the player go"},
    {"contract.clauses", "Release clauses in the contract: relegation, non-promotion and more"},
    {"contract.release_clause_fee", "Fee the contract keeps, also when no clause uses it"},
    {"contract.signing_on_fee", "Fee paid when the contract was signed"},
    {"contract.goal_bonus", "Paid for each goal"},
    {"contract.assist_bonus", "Paid for each assist"},
    {"contract.clean_sheet_bonus", "Paid for each clean sheet"},
    {"contract.clause_non_promotion", "1 in the contract, 2 used"},
    {"contract.clause_minimum_fee", "1 in the contract, 2 used"},
    {"contract.clause_non_playing", "1 in the contract, 2 used"},
    {"contract.clause_relegation", "1 in the contract, 2 used"},
    {"contract.clause_manager_job", "1 in the contract, 2 used"},
    {"contract.transfer_listed", "1 when the club has listed the player for transfer"},
    {"contract.loan_listed", "1 when the club has listed the player for loan"},
    {"contract.happiness", "-100 to 100. The game never shows it."},
    {"contract.leaving_on_free", "1 when the player leaves on a free at the end of the contract"},
    {"loan.club", "Club the player is on loan at"},
    {"loan.wage", "Wage a week in pounds on the loan contract"},
    {"loan.start_date", "Date the loan started"},
    {"loan.end_date", "Date the loan ends"},
};

// What each value means, in one short sentence, for the headings and the details. A field with no entry has no
// tooltip: its label says enough, or its meaning is not known.
static const struct {
    const char *name, *tip;
} TIPS[] = {
    {"age", "Age in years"},
    {"nation", "Main nationality"},
    {"nation2", "Second nationality"},
    {"club", "Club the person is contracted to"},
    {"club_job", "Job at the club, as the game's job number"},
    {"born", "Date of birth"},
    {"date_joined", "Date the person joined the club"},
    {"contract_end", "The staff record's copy. The game shows the contract's date."},
    {"wage", "The staff record's copy. The game shows the contract's wage."},
    {"value", "Transfer value in pounds"},
    {"current_ability", "Ability now, 1 to 200"},
    {"potential_ability", "Highest current ability the player can reach"},
    {"current_reputation", "Reputation now, up to 10,000"},
    {"home_reputation", "Reputation in the home nation"},
    {"world_reputation", "Reputation around the world"},
    {"reputation", "Club reputation, up to 10,000"},
    {"division", "League the team plays in"},
    {"last_division", "League the team played in last season"},
    {"stadium", "Home ground"},
    // Technical, 1 to 20
    {"corners", "Quality of corner kicks"},
    {"crossing", "Quality of crosses from wide"},
    {"dribbling", "Skill at running with the ball"},
    {"finishing", "Skill at scoring from chances"},
    {"handling", "Goalkeeper: skill at holding the ball"},
    {"heading", "Skill at heading the ball"},
    {"left_foot", "Skill with the left foot"},
    {"right_foot", "Skill with the right foot"},
    {"long_shots", "Skill at shooting from distance"},
    {"marking", "Skill at marking an opponent"},
    {"passing", "Quality of passing"},
    {"penalties", "Skill at taking penalties"},
    {"reflexes", "Goalkeeper: speed of reaction saves"},
    {"free_kicks", "Quality of free kicks"},
    {"tackling", "Skill at winning the ball in a tackle"},
    {"technique", "Quality of touch and control"},
    {"throw_ins", "Skill at taking throw-ins"},
    // Mental
    {"aggression", "How hard the player goes into challenges"},
    {"anticipation", "How well the player reads the play"},
    {"bravery", "Readiness to risk injury for the ball"},
    {"vision", "Skill at seeing and making chances for others"},
    {"decisions", "Quality of choices on the ball"},
    {"flair", "Readiness to try the unexpected"},
    {"leadership", "Effect on team-mates on the pitch"},
    {"movement", "Movement into space without the ball"},
    {"positioning", "Position when the team defends"},
    {"teamwork", "Readiness to play for the team"},
    {"work_rate", "Effort in each match"},
    // Physical
    {"acceleration", "Speed from a standing start"},
    {"agility", "Skill at turning and changing direction"},
    {"balance", "Skill at staying upright in a challenge"},
    {"jumping", "Height of a jump"},
    {"pace", "Top speed"},
    {"stamina", "How long the player keeps going in a match"},
    {"strength", "Strength in a challenge"},
    // Hidden: the game never shows these
    {"adaptability", "How fast the player settles in another country. The game never shows it."},
    {"ambition", "Wish to play at a higher level. The game never shows it."},
    {"consistency", "How often the player plays at full ability. The game never shows it."},
    {"determination", "Will to succeed"},
    {"dirtiness", "Readiness to foul. Lower is better. The game never shows it."},
    {"important_matches", "Form in big matches. The game never shows it."},
    {"injury_proneness", "Chance of injury. Lower is better. The game never shows it."},
    {"loyalty", "Attachment to the club. The game never shows it."},
    {"natural_fitness", "Fitness kept without training. The game never shows it."},
    {"one_on_ones", "Skill in one-on-one chances. The game never shows it."},
    {"pressure", "How well the player handles pressure. The game never shows it."},
    {"professionalism", "Attitude in training and off the pitch. The game never shows it."},
    {"sportsmanship", "Fair play. The game never shows it."},
    {"temperament", "Self-control when provoked. The game never shows it."},
    {"versatility", "Skill at playing in other positions. The game never shows it."},
};

// Words that keep capitals.
static const char *const UPPER[] = {"tv", "id", nullptr};

static bool step_unknown(const std::string &s);

static std::string words(const std::string &step, bool first) {
    if (step_unknown(step))
        return step; // a name with no known meaning stays as the schema has it
    for (const auto &l : LABELS)
        if (step == l.name) {
            std::string out = l.label;
            if (!first && !out.empty() && out[0] >= 'A' && out[0] <= 'Z' && !(out.size() > 1 && out[1] >= 'A' &&
                                                                                    out[1] <= 'Z'))
                out[0] = (char)(out[0] + 32);
            return out;
        }
    std::string out;
    size_t at = 0;
    while (at <= step.size()) {
        size_t cut = step.find('_', at);
        std::string word = step.substr(at, cut == std::string::npos ? std::string::npos : cut - at);
        bool upper = false;
        for (int u = 0; UPPER[u]; u++)
            upper |= word == UPPER[u];
        if (upper)
            for (char &c : word)
                c = (char)(c >= 'a' && c <= 'z' ? c - 32 : c);
        if (!word.empty()) {
            if (!out.empty())
                out += ' ';
            out += word;
        }
        if (cut == std::string::npos)
            break;
        at = cut + 1;
    }
    if (first && !out.empty() && out[0] >= 'a' && out[0] <= 'z')
        out[0] = (char)(out[0] - 32);
    return out;
}

std::string column_label(const char *name) {
    for (const auto &l : PATH_LABELS)
        if (name && std::strcmp(name, l.name) == 0)
            return l.label;
    std::string s = name ? name : "", out;
    size_t at = 0;
    bool first = true;
    while (at <= s.size()) {
        size_t dot = s.find('.', at);
        std::string w = words(s.substr(at, dot == std::string::npos ? std::string::npos : dot - at), first);
        if (!w.empty()) {
            if (!out.empty())
                out += ' ';
            out += w;
            first = false;
        }
        if (dot == std::string::npos)
            break;
        at = dot + 1;
    }
    return out;
}

static bool is_hex(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); }

static bool step_unknown(const std::string &s) {
    if (s.compare(0, 7, "unknown") == 0)
        return true;
    // A letter and two or three hex digits, one of them a number: b22, d29, b5e.
    if (s.size() >= 3 && s.size() <= 4 && s[0] >= 'a' && s[0] <= 'z') {
        bool hex = true, digit = false;
        for (size_t i = 1; i < s.size(); i++) {
            hex &= is_hex(s[i]);
            digit |= s[i] >= '0' && s[i] <= '9';
        }
        if (hex && digit)
            return true;
    }
    // A name, an underscore and two or three hex digits, one of them a number: comp_060, stadium_48.
    size_t under = s.rfind('_');
    if (under != std::string::npos && under > 0) {
        std::string end = s.substr(under + 1);
        bool hex = end.size() >= 2 && end.size() <= 3, digit = false;
        for (char c : end) {
            hex &= is_hex(c);
            digit |= c >= '0' && c <= '9';
        }
        if (hex && digit)
            return true;
    }
    return false;
}

bool column_unknown(const char *name) {
    for (int i = 0; name && RAW_FLAGS[i]; i++)
        if (std::strcmp(name, RAW_FLAGS[i]) == 0)
            return true;
    std::string s = name ? name : "";
    size_t at = 0;
    while (at <= s.size()) {
        size_t dot = s.find('.', at);
        if (step_unknown(s.substr(at, dot == std::string::npos ? std::string::npos : dot - at)))
            return true;
        if (dot == std::string::npos)
            break;
        at = dot + 1;
    }
    return false;
}

const char *column_tip(const char *name) {
    for (const auto &t : PATH_TIPS)
        if (name && std::strcmp(name, t.name) == 0)
            return t.tip;
    // Another path, such as club.reputation: the last step's meaning would mislead, so no tooltip.
    if (!name || std::strchr(name, '.'))
        return nullptr;
    for (const auto &t : TIPS)
        if (std::strcmp(name, t.name) == 0)
            return t.tip;
    return nullptr;
}

// Each group in the order of its labels: free_kicks is "Set pieces".
static const char *const TECHNICAL[] = {"corners",  "crossing", "dribbling",  "finishing", "handling",  "heading",
                                        "left_foot", "long_shots", "marking", "passing",   "penalties", "reflexes",
                                        "right_foot", "free_kicks", "tackling", "technique", "throw_ins", nullptr};
// Determination is a staff value, but the game shows it with a player's attributes (attribute 10 of the getter
// 0x543540, tools/make_search_expected.py), so it is here and not with the hidden values.
static const char *const MENTAL[] = {"aggression", "anticipation", "bravery",  "vision",   "decisions",
                                     "determination", "flair",     "leadership", "movement", "positioning",
                                     "teamwork",   "work_rate",    nullptr};
static const char *const PHYSICAL[] = {"acceleration", "agility", "balance", "jumping",
                                       "pace",         "stamina", "strength", nullptr};
// The values of the core's "hidden" columns (src/core/search.c) that the game never shows, in label order.
static const char *const HIDDEN[] = {"adaptability",     "ambition",        "consistency",
                                     "dirtiness",        "important_matches", "injury_proneness", "loyalty",
                                     "natural_fitness",  "one_on_ones",     "pressure",        "professionalism",
                                     "sportsmanship",    "temperament",     "versatility",     nullptr};

const AttrGroup ATTR_GROUPS[ATTR_GROUP_COUNT] = {
    {"Technical", TECHNICAL, false},
    {"Mental", MENTAL, false},
    {"Physical", PHYSICAL, false},
    {"Hidden", HIDDEN, true},
};

int attr_group_of(const char *name) {
    for (int g = 0; g < ATTR_GROUP_COUNT; g++)
        for (int i = 0; ATTR_GROUPS[g].fields[i]; i++)
            if (std::strcmp(name, ATTR_GROUPS[g].fields[i]) == 0)
                return g;
    return -1;
}

bool lower_is_better(const char *name) {
    return std::strcmp(name, "dirtiness") == 0 || std::strcmp(name, "injury_proneness") == 0;
}

int attr_band(double v) { return v <= 5 ? 0 : v <= 10 ? 1 : v <= 15 ? 2 : 3; }

int ability_band(double v) { return v < 120 ? 0 : v < 150 ? 1 : v < 175 ? 2 : 3; }

bool is_ability(const char *name) {
    return std::strcmp(name, "current_ability") == 0 || std::strcmp(name, "potential_ability") == 0;
}

bool is_money(const char *name) {
    static const char *const MONEY[] = {"value", "wage", "contract.wage", "loan.wage", "contract.release_clause",
                                        "contract.release_clause_fee", "contract.signing_on_fee",
                                        "contract.goal_bonus", "contract.assist_bonus", "contract.clean_sheet_bonus",
                                        nullptr};
    for (int i = 0; MONEY[i]; i++)
        if (std::strcmp(name, MONEY[i]) == 0)
            return true;
    return false;
}

std::string money_text(double pounds) {
    char out[64];
    const char *sign = pounds < 0 ? "-" : "";
    double p = std::fabs(pounds);
    if (p >= 999500.0) // from here "£1000K" would show
        std::snprintf(out, sizeof out, "%s\xC2\xA3%.1fM", sign, p / 1000000.0);
    else if (p >= 9950.0)
        std::snprintf(out, sizeof out, "%s\xC2\xA3%.0fK", sign, std::floor(p / 1000.0 + 0.5));
    else if (p >= 1000.0) // a wage of 1,500 is "£1.5K", not "£2K"
        std::snprintf(out, sizeof out, "%s\xC2\xA3%.1fK", sign, p / 1000.0);
    else
        std::snprintf(out, sizeof out, "%s\xC2\xA3%.0f", sign, p);
    return out;
}

std::string date_text(const std::string &iso) {
    static const char *const MONTHS[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                         "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    int y = 0, m = 0, d = 0;
    char tail = 0;
    if (iso.size() != 10 || std::sscanf(iso.c_str(), "%4d-%2d-%2d%c", &y, &m, &d, &tail) != 3 || m < 1 || m > 12 ||
        d < 1 || d > 31)
        return iso;
    char out[32];
    std::snprintf(out, sizeof out, "%d %s %d", d, MONTHS[m - 1], y);
    return out;
}

// True when text is "<word> row <digits>" with nothing after the digits.
static bool role_row(const std::string &text, const char *word) {
    std::string head = std::string(word) + " row ";
    if (text.compare(0, head.size(), head) != 0 || text.size() == head.size())
        return false;
    for (size_t i = head.size(); i < text.size(); i++)
        if (text[i] < '0' || text[i] > '9')
            return false;
    return true;
}

std::string delete_change_text(bool club, const std::string &line) {
    if (club) {
        size_t colon = line.find("): ");
        return colon != std::string::npos ? "Deleted: " + line.substr(colon + 3) : std::string("Deleted");
    }
    // The line ends with " and <h> staff_history row(s)", after the name, so the last " and " is that one. Before it
    // comes ", with player row <n>", ", with non_player row <n>" or "," alone.
    size_t and_at = line.rfind(" and ");
    if (and_at == std::string::npos)
        return "Deleted";
    long histories = std::strtol(line.c_str() + and_at + 5, nullptr, 10);
    std::string before = line.substr(0, and_at), with;
    size_t with_at = before.rfind(", with ");
    if (with_at != std::string::npos) {
        std::string role = before.substr(with_at + 7);
        with = role_row(role, "player") ? "his player details" : role_row(role, "non_player") ? "his staff details" : "";
    }
    std::string hist = histories <= 0   ? ""
                       : histories == 1 ? "1 career history row"
                                        : std::to_string(histories) + " career history rows";
    std::string text = "Deleted";
    if (!with.empty() || !hist.empty())
        text += ", with " + with + (!with.empty() && !hist.empty() ? " and " : "") + hist;
    return text;
}
