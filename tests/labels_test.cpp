// The labels of the window (src/ui/labels.cpp): plain names for schema fields, fields with no known meaning, and the
// attribute groups of a player. Exit 0 when every check holds.
// Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE).
#include <cstdio>
#include <cstring>
#include <string>

#include "labels.h"

static int failed = 0, checks = 0;

static void same(const std::string &got, const char *want, const char *what) {
    checks++;
    if (got != want) {
        std::printf("FAIL %s: got \"%s\", want \"%s\"\n", what, got.c_str(), want);
        failed++;
    }
}

static void is(bool got, bool want, const char *what) {
    checks++;
    if (got != want) {
        std::printf("FAIL %s: got %d, want %d\n", what, got, want);
        failed++;
    }
}

int main() {
    // The labels the task names.
    same(column_label("potential_ability"), "Potential", "potential");
    same(column_label("current_ability"), "Current ability", "current ability");
    same(column_label("age"), "Age", "age");
    same(column_label("nation"), "Nation", "nation");
    same(column_label("club"), "Club", "club");
    same(column_label("value"), "Value", "value");
    // The wage the game shows is the contract's; the staff record's is a copy (slice 7).
    same(column_label("contract.wage"), "Wage", "contract wage");
    same(column_label("wage"), "Record wage", "record wage");
    same(column_label("contract_end"), "Record contract end", "record contract end");
    same(column_label("contract.end_date"), "Contract ends", "contract ends");
    same(column_label("contract.release_clause"), "Release clause", "release clause");
    same(column_label("contract.clauses"), "Release clauses", "clauses");
    same(column_label("loan.club"), "Loan club", "loan club");
    same(column_label("contract.unknown_36"), "Contract unknown_36", "unknown contract field");
    // The game's own names for four attributes (cm0102-mac docs/research/2026-10-21-goalkeeper-attributes.md).
    same(column_label("vision"), "Creativity", "vision");
    same(column_label("movement"), "Off the ball", "movement");
    same(column_label("leadership"), "Influence", "leadership");
    same(column_label("free_kicks"), "Set pieces", "free kicks");
    // Any other name: words with a capital first letter.
    same(column_label("long_shots"), "Long shots", "long shots");
    same(column_label("work_rate"), "Work rate", "work rate");
    same(column_label("injury_proneness"), "Injury proneness", "injury proneness");
    same(column_label("this_month_tv_revenue"), "This month TV revenue", "TV");
    // A path: the first step's label, then the rest in small letters.
    same(column_label("club.reputation"), "Club reputation", "path");
    same(column_label("club.nation.name"), "Club nation name", "long path");
    same(column_label("row"), "Row", "row");
    // A field with no known meaning keeps its schema name.
    same(column_label("b22"), "b22", "unknown label");
    same(column_label("unknown_037"), "unknown_037", "unknown label 2");
    same(column_label("club.comp_060"), "Club comp_060", "unknown in a path");
    same(column_label(""), "", "empty");

    // Fields with no known meaning.
    const char *unknown[] = {"b22", "d29", "b5e", "b6d", "unknown_037", "unknown_0", "comp_060", "stadium_06e",
                             "stadium_48", "clubs_0b3", "staff_09b", "club.b22", "b22.name", "contract.unknown_3a",
                             "contract.type_and_flags", "contract.transfer_status", "contract.event_flags"};
    for (const char *n : unknown)
        is(column_unknown(n), true, n);
    const char *known[] = {"age", "nation2", "potential_ability", "nation_id", "b", "bed", "club.reputation", "row",
                           "name", "magic", "this_month_tv_revenue", "first_name", "free_kicks", "one_on_ones",
                           "contract.wage", "contract.clauses", "contract.transfer_listed", "loan.end_date"};
    for (const char *n : known)
        is(column_unknown(n), false, n);

    // The four groups of a player's attributes: every attribute in one group only.
    is(ATTR_GROUP_COUNT == 4, true, "four groups");
    same(ATTR_GROUPS[0].title, "Technical", "group 1");
    same(ATTR_GROUPS[1].title, "Mental", "group 2");
    same(ATTR_GROUPS[2].title, "Physical", "group 3");
    same(ATTR_GROUPS[3].title, "Hidden", "group 4");
    is(ATTR_GROUPS[3].hidden, true, "group 4 hidden");
    int seen = 0;
    for (int g = 0; g < ATTR_GROUP_COUNT; g++)
        for (int i = 0; ATTR_GROUPS[g].fields[i]; i++) {
            seen++;
            for (int h = 0; h < ATTR_GROUP_COUNT; h++)
                for (int j = 0; ATTR_GROUPS[h].fields[j]; j++)
                    if ((h != g || j != i) && std::strcmp(ATTR_GROUPS[g].fields[i], ATTR_GROUPS[h].fields[j]) == 0)
                        is(false, true, ATTR_GROUPS[g].fields[i]);
        }
    is(seen == 50, true, "50 attributes");
    is(attr_group_of("determination") == 1, true, "determination mental: the game shows it");
    is(attr_group_of("dirtiness") == 3, true, "dirtiness hidden");
    is(attr_group_of("vision") == 1, true, "vision mental");
    is(attr_group_of("pace") == 2, true, "pace physical");
    is(attr_group_of("corners") == 0, true, "corners technical");
    is(attr_group_of("age") == -1, true, "age no group");
    is(lower_is_better("dirtiness"), true, "dirtiness lower");
    is(lower_is_better("injury_proneness"), true, "injury lower");
    is(lower_is_better("pace"), false, "pace higher");

    // The bands of an attribute (1 to 20) and of an ability (1 to 200).
    is(attr_band(1) == 0 && attr_band(5) == 0 && attr_band(6) == 1 && attr_band(10) == 1, true, "bands low");
    is(attr_band(11) == 2 && attr_band(15) == 2 && attr_band(16) == 3 && attr_band(20) == 3, true, "bands high");
    is(ability_band(119) == 0 && ability_band(120) == 1 && ability_band(149) == 1, true, "ability low");
    is(ability_band(150) == 2 && ability_band(174) == 2 && ability_band(175) == 3, true, "ability high");

    // Money as the screens show it.
    same(money_text(25988471), "£26.0M", "millions");
    same(money_text(80000), "£80K", "thousands");
    same(money_text(2257919), "£2.3M", "small millions");
    same(money_text(950), "£950", "pounds");
    same(money_text(999600), "£1.0M", "just below a million");
    same(money_text(999400), "£999K", "below a million");
    same(money_text(1500), "£1.5K", "small wage");
    same(money_text(9960), "£10K", "ten thousand");
    same(money_text(0), "£0", "nothing");
    same(money_text(-1500000), "-£1.5M", "below nothing");
    is(is_money("contract.wage") && is_money("loan.wage") && is_money("contract.release_clause") &&
           is_money("wage") && is_money("value"), true, "money columns");
    is(is_money("contract.end_date") || is_money("contract.type") || is_money("age"), false, "not money");
    same(date_text("1985-02-05"), "5 Feb 1985", "date");
    same(date_text("2014-07-01"), "1 Jul 2014", "date 2");
    same(date_text("not a date"), "not a date", "not a date");
    same(date_text(""), "", "empty date");

    // Tooltips: every attribute has one sentence; the hidden ones say the game never shows them.
    same(column_tip("potential_ability"), "Highest current ability the player can reach", "potential tip");
    for (int g = 0; g < ATTR_GROUP_COUNT; g++)
        for (int i = 0; ATTR_GROUPS[g].fields[i]; i++) {
            const char *t = column_tip(ATTR_GROUPS[g].fields[i]);
            is(t != nullptr, true, ATTR_GROUPS[g].fields[i]);
            if (t)
                is(std::strstr(t, "never shows") != nullptr, ATTR_GROUPS[g].hidden, ATTR_GROUPS[g].fields[i]);
        }
    is(std::strstr(column_tip("dirtiness"), "Lower is better") != nullptr, true, "dirtiness tip");
    is(column_tip("b22") == nullptr, true, "unknown has no tip");
    is(column_tip("club.reputation") == nullptr, true, "path has no tip");
    is(column_tip("contract.wage") != nullptr && std::strstr(column_tip("contract.wage"), "game shows") != nullptr,
       true, "contract wage tip");
    is(column_tip("wage") != nullptr && std::strstr(column_tip("wage"), "contract") != nullptr, true,
       "record wage tip points to the contract");
    is(column_tip("contract.release_clause") != nullptr && column_tip("loan.club") != nullptr, true, "path tips");

    // The Changes list text of a delete (slice 8): words only, for each form of the --delete note line.
    same(delete_change_text(false, "delete staff 32699 (Thierry Henry), with player row 27665 and 9 staff_history rows"),
         "Deleted, with his player details and 9 career history rows", "delete player, 9 histories");
    same(delete_change_text(false, "delete staff 5 (Arsène Wenger), with non_player row 12 and 1 staff_history row"),
         "Deleted, with his staff details and 1 career history row", "delete non-player, 1 history");
    same(delete_change_text(false, "delete staff 0 (A), with player row 0 and 0 staff_history rows"),
         "Deleted, with his player details", "delete player, no history");
    same(delete_change_text(false, "delete staff 7 (no name), and 2 staff_history rows"),
         "Deleted, with 2 career history rows", "delete with no role row");
    same(delete_change_text(false, "delete staff 7 (no name), and 0 staff_history rows"), "Deleted", "delete bare");
    same(delete_change_text(false, "delete staff 8 (Smith and Jones), with player row 3 and 2 staff_history rows"),
         "Deleted, with his player details and 2 career history rows", "a name holding \" and \"");
    same(delete_change_text(false, "delete staff 9 (X, with player row 4), and 0 staff_history rows"), "Deleted",
         "a name holding \", with player row\" and no role row");
    same(delete_change_text(true, "delete club 10 (Grimsby Town): 53 people at the club now have no club"),
         "Deleted: 53 people at the club now have no club", "delete club");

    std::printf("%d of %d checks pass\n", checks - failed, checks);
    return failed ? 1 : 0;
}
