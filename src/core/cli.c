/* The command line, with no screens. See README.md, "Command line".
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#include "cli.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dataset.h"
#include "dbcheck.h"
#include "delete.h"
#include "dump.h"
#include "edit.h"
#include "files.h"
#include "saved.h"
#include "gamefind.h"
#include "schema.h"
#include "scoutlist.h"
#include "search.h"
#include "text.h"
#include "version.h"

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#endif

static const char USAGE[] =
    "Usage: bosman-editor [--schema <game or schema.json>] [--save <file> | --database <folder>]\n"
    "                     [--format text|tsv|csv] [--tables] [--parts] [--dump <table> <row>]...\n"
    "       bosman-editor --schema <...> --save <file> --search player|staff|team [--where <filter>]...\n"
    "                     [--columns <list>] [--sort <list>] [--limit <n>] [--csv <file>]\n"
    "                     [--pls <file.pls>]\n"
    "       bosman-editor --schema <...> --save <file> --search player --compare <row> <row> [--columns <list>]\n"
    "       bosman-editor --schema <...> --save <file> --search ... --save-search <name>\n"
    "       bosman-editor --schema <...> --save <file> --run-search <name> [--limit <n>] [--csv <file>] [--pls <file>]\n"
    "       bosman-editor --saved-searches | --delete-search <name>\n"
    "       bosman-editor --schema <...> --save <file> --set <table> <row> <field>=<value>... [--out <file>]\n"
    "       bosman-editor --schema <...> --save <file> --move <player row> <club row>... [--out <file>]\n"
    "       bosman-editor --schema <...> --database <folder> --set <table> <row> <field>=<value>... [--out <folder>]\n"
    "       bosman-editor --schema <...> --database <folder> --create player|staff|club [--from <row>]\n"
    "                     [--set <table> new <field>=<value>]... [--out <folder>]\n"
    "       bosman-editor --schema <...> --save <file> | --database <folder> --set ... --move ... --check\n"
    "       bosman-editor --schema <...> --save <file> | --database <folder> --edit-fields player|staff|team <row>\n"
    "       bosman-editor --schema <...> --list-edits\n"
    "       bosman-editor --schema <...> --check-database <folder> [--format text|tsv]\n"
    "       bosman-editor --schema <...> --fix-database <folder> [--out <folder>]\n"
    "       bosman-editor --schema <...> --database <folder> --delete staff|club <row>... [--out <folder> | --check]\n"
    "       bosman-editor --find-game | --version\n"
    "\n"
    "  --schema        the game (its folder, its Mac app or its Linux AppImage) or its schema.json, or built-in.\n"
    "                  Without it, the app finds the game by itself. When it finds no game, it uses the schema\n"
    "                  built into it, the one of game release " BOSMAN_BUILTIN_GAME_RELEASE ".\n"
    "  --find-game     prints the game that the app finds by itself\n"
    "  --save          a saved game (.sav)\n"
    "  --database      a database folder (the folder that holds index.dat)\n"
    "  --tables        lists each table with its rows\n"
    "  --parts         lists the parts of the save\n"
    "  --dump          prints one row of a table, field by field\n"
    "  --search        searches the players, the staff or the teams\n"
    "  --where         a filter: a column, one of = != < <= > >= ~ (contains), and a value; a | between texts\n"
    "                  means any of them. Give --where again for each filter: a row must match them all\n"
    "  --columns       the columns, with commas between them: field names, paths such as club.reputation,\n"
    "                  or default, hidden and all. +name adds to the default columns\n"
    "  --sort          the columns to sort by, with commas between them; -name sorts highest first\n"
    "  --limit         prints at most this many rows\n"
    "  --compare       prints two rows of the search side by side\n"
    "  --csv           writes the result to a CSV file\n"
    "  --pls           writes the players of the result to a scout list that the game's Short List loads\n"

    "  --list-columns  lists the columns of the search\n"
    "  --format        text (the default), tsv or csv\n"
    "  --save-search   runs the search and keeps it under a name, in place of a search with that name\n"
    "  --run-search    runs a kept search again\n"
    "  --saved-searches lists the kept searches\n"
    "  --delete-search removes a kept search\n"
    "  --settings      the folder of the kept searches (default: the app's settings folder, which the window\n"
    "                  app uses as well)\n"
    "  --set           Edit mode: changes a field of a row of the save, for example --set player 1234 finishing=15.\n"
    "                  Give --set again for each change. The app checks each value, makes every change or none,\n"
    "                  and writes the edited save to a new file. Your save stays as it is. With --database, it\n"
    "                  writes the edited database to a new folder, which the game lists as a custom database.\n"
    "                  The database stays as it is\n"
    "  --move          Edit mode: moves a player to another club, for example --move 1297 742. The player row is\n"
    "                  the row of a player search (his staff row), the club row that of a team search. The move\n"
    "                  takes him out of his old squad, puts him in the new one and changes his contract to the new\n"
    "                  club. A move that would leave him in two squads is refused, as is a player on loan or with\n"
    "                  an offer open. Give --move again for each player. It goes with --set in one new file\n"
    "  --out           the new file of --set and --move (default: \"<save> (edited).sav\" next to the save), or\n"
    "                  the new folder of an edited database (default: \"<database> (edited)\" in the game's\n"
    "                  Databases folder). It must not exist yet\n"
    "  --create        with --database: a new player, staff member (a non-player) or club, from the blank form or,\n"
    "                  with --from, a copy of a staff row (a person) or a club row. --set <table> new <field>=<value>\n"
    "                  then names the new row: staff, player or non_player of a new person, club of a new club. A new\n"
    "                  person takes first_name, second_name, common_name, born, nation, club (a club row, none for a\n"
    "                  free agent, or new for the club of the last --create club) and club_job (a staff member: 1\n"
    "                  chairman, 2 to 4 director, 5 manager, 6 or 7 assistant, 8 coach, 9 scout, 10 physio) and\n"
    "                  date_joined, and every field of --list-edits. The blank form of a player needs born, nation,\n"
    "                  club, current_ability, potential_ability and a position at 15 or more (midfielder=20, for\n"
    "                  example). A new club takes name, short_name, nation,\n"
    "                  division, last_division and stadium, and its blank form needs name, nation, division, stadium\n"
    "                  and reputation. A person joins the first free place of his club's list; a club goes after the\n"
    "                  last club, and the national teams move up one row. --set club <row> division=<club_comp row>\n"
    "                  moves a club of the database to another league of its nation, and division=none out of the\n"
    "                  leagues. Give --create again for each\n"
    "                  new row\n"
    "  --list-edits    lists the fields that --set changes, with the values the game accepts\n"
    "  --check         with --set and --move: runs every check and prints the changes, and writes nothing\n"
    "  --check-database checks a whole database: the counts and the header of index.dat, each id that\n"
    "                  points to nothing, the id of each row that records link to, and the nations and the\n"
    "                  counts of the names. It prints every fault, and says which ones --fix-database mends.\n"
    "                  Exit code 0 when it finds no fault, 3 when it finds some. It changes nothing\n"
    "  --fix-database  writes the database to a new folder with the counts of index.dat and each id that\n"
    "                  points to nothing mended (an id becomes -1), and prints the faults left to fix by\n"
    "                  hand. The new folder is --out, or \"<database> (fixed)\" where --set puts\n"
    "                  \"<database> (edited)\". The database stays as it is\n"
    "  --delete        deletes a person (staff and his row) or a club (club and its row) in a database, for\n"
    "                  example --delete staff 1234. Give --delete again for each row: rows are those of the\n"
    "                  database you give. A person goes with his player or non-player row and his history rows,\n"
    "                  and every row after a deleted one moves up, with each link to it. A link to a deleted\n"
    "                  row becomes -1 (no record): the people of a deleted club have no club. The app runs\n"
    "                  the whole database check before the write and writes nothing when the result has a\n"
    "                  fault the database did not have. National teams and manager rows are refused. It\n"
    "                  writes a new folder (--out, or \"<database> (edited)\" as --set does); --check writes none\n"
    "  --edit-fields   lists the fields Edit mode changes for one row of a search (a player's or a staff\n"
    "                  member's staff row, a team's club row): table, row, field, kind, values, value now,\n"
    "                  and why a field cannot change. The window's edit form shows the same\n"
    "Without --set or --move, the app only reads. It never changes a save or a database, and --set and --move\n"
    "never change the save or the database they read.\n";

typedef enum { ACT_TABLES, ACT_PARTS, ACT_DUMP, ACT_SEARCH, ACT_FIELDS } action_kind;

typedef struct {
    action_kind kind;
    const char *table;
    long row;
} action;

static int usage(const char *what) {
    fprintf(stderr, "%s\n\n%s", what, USAGE);
    return 2;
}

/* What --search and its options ask for. */
typedef struct {
    int kind; /* -1: no search */
    const char **where;
    int where_count;
    const char *columns, *sort, *csv, *pls;
    long limit;
    int compare;
    long compare_rows[2];
    int list_columns;
    const char *run_name; /* --run-search: the kept search, for messages */
} search_request;

/* A message about a search, with the name of the kept search it runs. */
static void report(const search_request *q, const char *err) {
    if (q->run_name)
        fprintf(stderr, "The saved search \"%s\": %s\n", q->run_name, err);
    else
        fprintf(stderr, "%s\n", err);
}

static int run_search(dataset *d, const search_request *q, int format, const char *save_path) {
    char err[1024];
    search s;
    if (search_open(&s, d, (search_kind)q->kind, err, sizeof err)) {
        report(q, err);
        return 1;
    }
    table_format tf = format == 2 ? TABLE_CSV : format == 1 ? TABLE_TSV : TABLE_TEXT;
    search_column *cols = NULL;
    int count = 0, code = 0;
    if (q->list_columns) {
        if (search_columns_all(&s, &cols, &count, err, sizeof err)) {
            report(q, err);
            return 1;
        }
        for (int i = 0; i < count; i++) {
            const search_column *c = &cols[i];
            const char *type = c->special == COLUMN_ROW ? "row" : c->special == COLUMN_NAME ? "text"
                               : c->rating                ? "rating"
                                                          : c->field->type_name;
            printf(tf == TABLE_TEXT ? "%-26s %s\n" : "%s\t%s\n", c->name, type);
        }
        search_columns_free(cols, count);
        return 0;
    }
    if (q->compare && (!q->columns || strcmp(q->columns, "all") == 0)
            ? search_columns_all(&s, &cols, &count, err, sizeof err)
            : search_columns_parse(&s, q->columns, &cols, &count, err, sizeof err)) {
        report(q, err);
        return 2;
    }
    int shown = count;
    FILE *out = stdout, *csv_file = NULL;
    char written[1200] = "";
    if (q->csv) {
        if (search_csv_path_check(q->csv, save_path, err, sizeof err)) {
            fprintf(stderr, "--csv %s\n", err);
            search_columns_free(cols, count);
            return 2;
        }
        tf = TABLE_CSV;
    }
    if (q->pls && (q->compare || s.kind == SEARCH_TEAM || q->csv || scoutlist_path_check(q->pls, save_path, err, sizeof err))) {
        fprintf(stderr, "--pls %s\n", q->compare || s.kind == SEARCH_TEAM || q->csv
                                          ? "writes the players of a player or staff search, without --compare or --csv."
                                          : err);
        search_columns_free(cols, count);
        return 2;
    }
    if (q->compare) {
        if (search_compare_check(&s, q->compare_rows[0], q->compare_rows[1], err, sizeof err)) {
            report(q, err);
            search_columns_free(cols, count);
            return 2;
        }
        if (q->csv && !(csv_file = open_write(q->csv))) {
            fprintf(stderr, "%s cannot be written: %s.\n", q->csv, strerror(errno));
            search_columns_free(cols, count);
            return 1;
        }
        if (csv_file)
            out = csv_file;
        code = search_compare(out, &s, cols, count, q->compare_rows[0], q->compare_rows[1], tf, err, sizeof err);
        if (code)
            report(q, err);
    } else {
        search_filter *filters = calloc((size_t)q->where_count + 1, sizeof *filters);
        int filter_count = 0;
        search_result r;
        if (!filters) {
            code = 1;
        }
        for (int i = 0; i < q->where_count && !code; i++) {
            if (search_filter_parse(&s, q->where[i], &cols, &count, &filters[filter_count], err, sizeof err)) {
                report(q, err);
                code = 2;
            } else {
                filter_count++;
            }
        }
        if (!code && (code = search_run(&s, cols, count, filters, filter_count, q->sort, q->limit, &r, err,
                                        sizeof err)) != 0)
            report(q, err);
        if (!code && q->pls) {
            long put = 0;
            if (scoutlist_write(d, r.rows, r.row_count, q->pls, &put, err, sizeof err)) {
                report(q, err);
                code = 1;
            } else {
                printf("%ld players written to %s (%ld found of %ld %s rows%s)\n", put, q->pls, r.found, r.total,
                       search_kind_name(s.kind), put < r.row_count ? "; the rest are not players" : "");
            }
            search_result_free(&r);
        } else if (!code) {
            if (q->csv && !(csv_file = open_write(q->csv))) {
                fprintf(stderr, "%s cannot be written: %s.\n", q->csv, strerror(errno));
                code = 1;
            } else {
                if (csv_file)
                    out = csv_file;
                search_print(out, &s, cols, shown, &r, tf);
                if (q->csv)
                    snprintf(written, sizeof written, "%ld rows written to %s (%ld found of %ld %s rows)\n",
                             r.row_count, q->csv, r.found, r.total, search_kind_name(s.kind));
                else if (tf == TABLE_TEXT && r.row_count < r.found)
                    printf("%ld found of %ld %s rows, %ld shown\n", r.found, r.total, search_kind_name(s.kind),
                           r.row_count);
                else if (tf == TABLE_TEXT)
                    printf("%ld found of %ld %s rows\n", r.found, r.total, search_kind_name(s.kind));
            }
            search_result_free(&r);
        }
        for (int i = 0; i < filter_count; i++)
            search_filter_free(&filters[i]);
        free(filters);
    }
    if (csv_file) {
        if (fclose(csv_file) != 0 && !code) {
            fprintf(stderr, "%s cannot be written: %s.\n", q->csv, strerror(errno));
            code = 1;
        }
        if (!code && q->compare)
            printf("Comparison written to %s\n", q->csv);
        else if (!code)
            fputs(written, stdout);
    }
    search_columns_free(cols, count);
    return code;
}

static void list_tables(dataset *d, dump_format format) {
    printf(format == DUMP_TSV ? "table\trows\trecord\tfrom\n" : "%-20s %9s  %-20s %s\n", "table", "rows", "record",
           "from");
    for (int i = 0; i < d->table_count; i++) {
        const dataset_table *t = &d->tables[i];
        if (!t->record)
            continue;
        char from[512] = "";
        size_t n = 0;
        if (d->is_save) {
            for (int k = 0; k < t->table->part_count; k++)
                n += (size_t)snprintf(from + n, n < sizeof from ? sizeof from - n : 0, "%s%s", k ? " " : "",
                                      t->table->parts[k]);
        } else {
            for (int k = 0; k < t->table->database_id_count; k++)
                n += (size_t)snprintf(from + n, n < sizeof from ? sizeof from - n : 0, "%stable id %d",
                                      k ? ", " : "", t->table->database_ids[k]);
        }
        if (i >= d->schema->table_count)
            snprintf(from, sizeof from, "a section of %.*s", (int)strcspn(t->table->name, "/"), t->table->name);
        if (t->missing_part) {
            size_t used = strlen(from);
            snprintf(from + used, sizeof from - used, " (this save has no %s)", t->missing_part);
        }
        if (format == DUMP_TSV)
            printf("%s\t%ld\t%s\t%s\n", t->table->name, t->rows, t->record->name, from);
        else
            printf("%-20s %9ld  %-20s %s\n", t->table->name, t->rows, t->record->name, from);
    }
    if (d->section_note[0])
        fprintf(stderr, "%s\n", d->section_note);
}

static void list_parts(dataset *d, dump_format format) {
    printf(format == DUMP_TSV ? "part\tbytes\tin\n" : "%-44s %12s  %s\n", "part", "bytes", "in");
    for (int k = 0; k < d->save.part_count; k++) {
        const save_part *p = &d->save.parts[k];
        char name[1024];
        text_to_utf8((const unsigned char *)p->name, strlen(p->name), name, sizeof name, 1);
        const char *in = p->merged_in >= 0 ? d->save.parts[p->merged_in].name : "";
        if (format == DUMP_TSV)
            printf("%s\t%u\t%s\n", name, (unsigned)p->size, in);
        else
            printf("%-44s %12u  %s\n", name, (unsigned)p->size, in);
    }
}

/* The settings folder: --settings, or the app's own. NULL with a message printed. The caller frees. */
static char *settings_of(const char *given) {
    char why[512];
    if (given) {
        size_t n = strlen(given) + 1;
        char *p = malloc(n);
        if (p)
            memcpy(p, given, n);
        return p;
    }
    char *p = settings_folder(why, sizeof why);
    if (!p)
        fprintf(stderr, "The saved searches have no folder: %s. Give one with --settings.\n", why);
    return p;
}

static void put_tsv_text(const char *t) {
    for (; t && *t; t++)
        putchar(*t == '\t' || *t == '\n' || *t == '\r' ? ' ' : *t);
}

static int list_saved(const char *folder, dump_format format) {
    char err[2048];
    saved_list list;
    if (saved_load(folder, &list, err, sizeof err)) {
        fprintf(stderr, "%s\n", err);
        return 1;
    }
    if (format == DUMP_TSV)
        printf("name\tkind\twhere\tcolumns\tsort\tlimit\n");
    else if (!list.count)
        printf("No saved searches in %s.\n", folder);
    for (int i = 0; i < list.count; i++) {
        const saved_search *q = &list.items[i];
        if (format == DUMP_TSV) {
            put_tsv_text(q->name);
            printf("\t%s\t", search_kind_name((search_kind)q->kind));
            for (int k = 0; k < q->where_count; k++) {
                if (k)
                    fputs(" and ", stdout);
                put_tsv_text(q->where[k]);
            }
            putchar('\t');
            put_tsv_text(q->columns);
            putchar('\t');
            put_tsv_text(q->sort);
            putchar('\t');
            if (q->limit >= 0)
                printf("%ld", q->limit);
            putchar('\n');
            continue;
        }
        printf("%s\n  %s search", q->name, search_kind_name((search_kind)q->kind));
        for (int k = 0; k < q->where_count; k++)
            printf("%s%s", k ? " and " : " where ", q->where[k]);
        printf("\n  columns: %s; sort: %s", q->columns ? q->columns : "default", q->sort ? q->sort : "row order");
        if (q->limit >= 0)
            printf("; at most %ld rows", q->limit);
        putchar('\n');
    }
    saved_list_free(&list);
    return 0;
}

static int delete_saved(const char *folder, const char *name) {
    char err[2048];
    int removed = 0;
    if (saved_change(folder, NULL, name, &removed, err, sizeof err)) {
        fprintf(stderr, "%s\n", err);
        return 1;
    }
    if (!removed) {
        fprintf(stderr, "No saved search is called \"%s\". --saved-searches lists them.\n", name);
        return 2;
    }
    printf("Saved search \"%s\" deleted.\n", name);
    return 0;
}

/* The kept searches and the settings folder of this run, freed by cli_main. */
static saved_list g_kept;
static char *g_settings;
/* The changes of --set, freed by cli_main. */
static edit_change *g_edits;
static int g_edit_count;
/* The creates of --create, freed by cli_main. */
static edit_create *g_creates;
static int g_create_count;
/* The moves of --move, freed by cli_main. */
static edit_move *g_moves;
static int g_move_count;
/* The deletes of --delete, freed by cli_main. */
static delete_request *g_deletes;
static int g_delete_count;

static int cli_run(int argc, char **argv);

int cli_main(int argc, char **argv) {
    memset(&g_kept, 0, sizeof g_kept);
    g_settings = NULL;
    g_edits = NULL;
    g_edit_count = 0;
    g_moves = NULL;
    g_move_count = 0;
    g_creates = NULL;
    g_create_count = 0;
    g_deletes = NULL;
    g_delete_count = 0;
    int code = cli_run(argc, argv);
    free(g_creates);
    g_creates = NULL;
    g_create_count = 0;
    free(g_deletes);
    g_deletes = NULL;
    g_delete_count = 0;
    free(g_moves);
    g_moves = NULL;
    g_move_count = 0;
    for (int i = 0; i < g_edit_count; i++)
        free((char *)g_edits[i].field);
    free(g_edits);
    g_edits = NULL;
    g_edit_count = 0;
    saved_list_free(&g_kept);
    free(g_settings);
    g_settings = NULL;
    return code;
}

static int cli_run(int argc, char **argv) {
    const char *schema_path = NULL, *save_path = NULL, *db_path = NULL;
    const char *settings_given = NULL, *save_name = NULL, *run_name = NULL, *delete_name = NULL;
    int list_kept = 0, limit_given = 0;
    dump_format format = DUMP_TEXT;
    int csv_format = 0;
    search_request q;
    memset(&q, 0, sizeof q);
    q.kind = -1;
    q.limit = -1;
    q.where = calloc((size_t)argc + 1, sizeof *q.where);
    if (!q.where)
        return 1;
    action *actions = calloc((size_t)argc + 1, sizeof *actions);
    int action_count = 0;
    if (!actions) {
        free(q.where);
        return 1;
    }
    g_edits = calloc((size_t)argc + 1, sizeof *g_edits);
    g_moves = calloc((size_t)argc + 1, sizeof *g_moves);
    g_creates = calloc((size_t)argc + 1, sizeof *g_creates);
    g_deletes = calloc((size_t)argc + 1, sizeof *g_deletes);
    int last_club_create = 0;
    int list_edits = 0, check_only = 0;
    const char *check_db = NULL, *fix_db = NULL;
    const char *out_path = NULL;
    if (!g_edits || !g_moves || !g_creates || !g_deletes) {
        free(actions);
        free(q.where);
        return 1;
    }
#ifdef _WIN32
    _setmode(_fileno(stdout), _O_BINARY); /* the same bytes as on the Mac and Linux: UTF-8, lines end with \n */
    SetConsoleOutputCP(CP_UTF8);
#endif
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        int more = argc - i - 1;
        if (strcmp(a, "--version") == 0) {
            printf("Bosman Editor %s (reads schema version %d)\n", BOSMAN_VERSION, SCHEMA_VERSION_KNOWN);
            free(actions);
            free(q.where);
            return 0;
        } else if (strcmp(a, "--help") == 0 || strcmp(a, "-h") == 0) {
            printf("Bosman Editor %s\n\n%s", BOSMAN_VERSION, USAGE);
            free(actions);
            free(q.where);
            return 0;
        } else if (strcmp(a, "--find-game") == 0) {
            char *game = game_find();
            if (game)
                printf("Game: %s\n", game);
            else
                printf("No game found. The app uses the built-in schema of Bosman Edition %s.\n",
                       BOSMAN_BUILTIN_GAME_RELEASE);
            free(game);
            free(actions);
            free(q.where);
            return 0;
        } else if (strcmp(a, "--schema") == 0 && more >= 1) {
            schema_path = argv[++i];
        } else if (strcmp(a, "--save") == 0 && more >= 1) {
            save_path = argv[++i];
        } else if (strcmp(a, "--database") == 0 && more >= 1) {
            db_path = argv[++i];
        } else if (strcmp(a, "--format") == 0 && more >= 1) {
            const char *f = argv[++i];
            csv_format = strcmp(f, "csv") == 0;
            if (strcmp(f, "tsv") == 0)
                format = DUMP_TSV;
            else if (strcmp(f, "text") == 0)
                format = DUMP_TEXT;
            else if (!csv_format) {
                free(actions);
               free(q.where);
                return usage("--format is text, tsv or csv.");
            }
        } else if (strcmp(a, "--set") == 0 && more >= 3) {
            edit_change *e = &g_edits[g_edit_count];
            char *end;
            errno = 0;
            int is_new = strcmp(argv[i + 2], "new") == 0;
            if (is_new) {
                if (!g_create_count) {
                    free(actions);
                    free(q.where);
                    return usage("--set <table> new names the row of a --create: give --create before it.");
                }
                e->created = g_create_count;
                e->row = 0;
                end = "";
            } else {
                e->row = strtol(argv[i + 2], &end, 10);
            }
            const char *eq = strchr(argv[i + 3], '=');
            if (*end || !argv[i + 2][0] || errno || e->row < 0 || !eq || eq == argv[i + 3]) {
                free(actions);
                free(q.where);
                return usage("--set needs a table, a row number and field=value, for example --set player 12 "
                             "finishing=15.");
            }
            e->table = argv[i + 1];
            /* The field name ends at the =; argv stays as it is, so the name is copied. */
            size_t n = (size_t)(eq - argv[i + 3]);
            char *name = malloc(n + 1);
            if (!name) {
                free(actions);
                free(q.where);
                return 1;
            }
            memcpy(name, argv[i + 3], n);
            name[n] = 0;
            e->field = name;
            e->value = eq + 1;
            if (strcmp(e->value, "new") == 0)
                e->value_created = last_club_create;
            g_edit_count++;
            i += 3;
        } else if (strcmp(a, "--create") == 0 && more >= 1) {
            const char *k = argv[++i];
            int kind = strcmp(k, "player") == 0 ? EDIT_CREATE_PLAYER : strcmp(k, "staff") == 0 ? EDIT_CREATE_STAFF
                       : strcmp(k, "club") == 0 ? EDIT_CREATE_CLUB : 0;
            if (!kind) {
                free(actions);
                free(q.where);
                return usage("--create makes a player, staff or club.");
            }
            g_creates[g_create_count++] = (edit_create){kind, -1};
            if (kind == EDIT_CREATE_CLUB)
                last_club_create = g_create_count;
        } else if (strcmp(a, "--from") == 0 && more >= 1) {
            char *end;
            errno = 0;
            long row = strtol(argv[i + 1], &end, 10);
            if (!g_create_count || g_creates[g_create_count - 1].from >= 0 || *end || !argv[i + 1][0] || errno ||
                row < 0) {
                free(actions);
                free(q.where);
                return usage("--from follows --create and gives the row to copy: a staff row for a person, a club "
                             "row for a club, for example --create player --from 1297.");
            }
            g_creates[g_create_count - 1].from = row;
            i++;
        } else if (strcmp(a, "--move") == 0 && more >= 2) {
            edit_move *m = &g_moves[g_move_count];
            char *end1, *end2;
            errno = 0;
            m->staff = strtol(argv[i + 1], &end1, 10);
            int bad = *end1 || !argv[i + 1][0] || errno;
            errno = 0;
            m->club = strtol(argv[i + 2], &end2, 10);
            if (bad || *end2 || !argv[i + 2][0] || errno || m->staff < 0 || m->club < 0) {
                free(actions);
                free(q.where);
                return usage("--move needs the row of a player and the row of a club, for example --move 1297 742.");
            }
            g_move_count++;
            i += 2;
        } else if (strcmp(a, "--delete") == 0 && more >= 2) {
            delete_request *d = &g_deletes[g_delete_count];
            char *end;
            errno = 0;
            d->kind = strcmp(argv[i + 1], "staff") == 0 ? DELETE_STAFF : strcmp(argv[i + 1], "club") == 0 ? DELETE_CLUB : 0;
            d->row = strtol(argv[i + 2], &end, 10);
            if (!d->kind || *end || !argv[i + 2][0] || errno || d->row < 0) {
                free(actions);
                free(q.where);
                return usage("--delete needs staff or club and a row number, for example --delete staff 1234.");
            }
            g_delete_count++;
            i += 2;
        } else if (strcmp(a, "--out") == 0 && more >= 1) {
            out_path = argv[++i];
        } else if (strcmp(a, "--list-edits") == 0) {
            list_edits = 1;
        } else if (strcmp(a, "--check") == 0) {
            check_only = 1;
        } else if (strcmp(a, "--check-database") == 0 && more >= 1) {
            check_db = argv[++i];
        } else if (strcmp(a, "--fix-database") == 0 && more >= 1) {
            fix_db = argv[++i];
        } else if (strcmp(a, "--edit-fields") == 0 && more >= 2) {
            char *end;
            errno = 0;
            long row = strtol(argv[i + 2], &end, 10);
            if (search_kind_from_name(argv[i + 1]) < 0 || *end || !argv[i + 2][0] || errno) {
                free(actions);
                free(q.where);
                return usage("--edit-fields needs player, staff or team and a row number.");
            }
            actions[action_count].kind = ACT_FIELDS;
            actions[action_count].table = argv[i + 1];
            actions[action_count].row = row;
            action_count++;
            i += 2;
        } else if (strcmp(a, "--tables") == 0) {
            actions[action_count++].kind = ACT_TABLES;
        } else if (strcmp(a, "--parts") == 0) {
            actions[action_count++].kind = ACT_PARTS;
        } else if (strcmp(a, "--dump") == 0 && more >= 2) {
            char *end;
            errno = 0;
            long row = strtol(argv[i + 2], &end, 10);
            if (*end || !argv[i + 2][0] || errno) {
                free(actions);
                free(q.where);
                return usage("--dump needs a table name and a row number.");
            }
            actions[action_count].kind = ACT_DUMP;
            actions[action_count].table = argv[i + 1];
            actions[action_count].row = row;
            action_count++;
            i += 2;
        } else if (strcmp(a, "--search") == 0 && more >= 1) {
            q.kind = search_kind_from_name(argv[++i]);
            if (q.kind < 0) {
                free(actions);
                free(q.where);
                return usage("--search is player, staff or team.");
            }
        } else if (strcmp(a, "--where") == 0 && more >= 1) {
            q.where[q.where_count++] = argv[++i];
        } else if (strcmp(a, "--columns") == 0 && more >= 1) {
            q.columns = argv[++i];
        } else if (strcmp(a, "--sort") == 0 && more >= 1) {
            q.sort = argv[++i];
        } else if (strcmp(a, "--csv") == 0 && more >= 1) {
            q.csv = argv[++i];
        } else if (strcmp(a, "--pls") == 0 && more >= 1) {
            q.pls = argv[++i];
        } else if (strcmp(a, "--list-columns") == 0) {
            q.list_columns = 1;
        } else if (strcmp(a, "--settings") == 0 && more >= 1) {
            settings_given = argv[++i];
        } else if (strcmp(a, "--save-search") == 0 && more >= 1) {
            save_name = argv[++i];
        } else if (strcmp(a, "--run-search") == 0 && more >= 1) {
            run_name = argv[++i];
        } else if (strcmp(a, "--delete-search") == 0 && more >= 1) {
            delete_name = argv[++i];
        } else if (strcmp(a, "--saved-searches") == 0) {
            list_kept = 1;
        } else if ((strcmp(a, "--limit") == 0 && more >= 1) || (strcmp(a, "--compare") == 0 && more >= 2)) {
            int n = a[2] == 'l' ? 1 : 2;
            for (int k = 0; k < n; k++) {
                char *end;
                errno = 0;
                long v = strtol(argv[i + 1 + k], &end, 10);
                if (*end || !argv[i + 1 + k][0] || errno || v < 0 || (n == 1 && v > SAVED_LIMIT_MAX)) {
                    free(actions);
                   free(q.where);
                    return usage(n == 1 ? "--limit needs a number from 0 to 2147483647."
                                        : "--compare needs two row numbers.");
                }
                if (n == 1) {
                    q.limit = v;
                    limit_given = 1;
                }
                else
                    q.compare_rows[k] = v;
            }
            q.compare |= n == 2;
            i += n;
        } else {
            char what[512];
            snprintf(what, sizeof what, "Unknown or incomplete option: %s", a);
            free(actions);
           free(q.where);
            return usage(what);
        }
    }
    /* Edit mode: --set and --move with --save and nothing else that reads or writes. */
    int editing = g_edit_count || g_move_count || g_create_count;
    /* The whole database check and fix: alone, with --schema, --format and (the fix) --out. */
    if (check_db || fix_db) {
        const char *bad = NULL;
        if (check_db && fix_db)
            bad = "Give --check-database or --fix-database, not both.";
        else if (editing || check_only || list_edits || save_path || db_path || action_count || q.kind >= 0 ||
                 q.where_count || q.columns || q.sort || q.csv || q.pls || q.compare || q.list_columns || save_name ||
                 run_name || delete_name || list_kept)
            bad = "Give --check-database and --fix-database alone, with --schema, --format and --out.";
        else if (check_db && out_path)
            bad = "--check-database writes nothing, so it takes no --out.";
        else if (csv_format)
            bad = "--check-database prints text or tsv.";
        if (bad) {
            free(actions);
            free(q.where);
            return usage(bad);
        }
    }
    /* --delete: with --database, and --out or --check, and nothing else. */
    if (g_delete_count) {
        const char *bad = NULL;
        if (editing)
            bad = "Give --delete alone, not with --set, --move or --create: the rows of --set would move with the "
                  "delete.";
        else if (save_path || !db_path)
            bad = "--delete deletes in a database: give --database <folder>. A save cannot take a delete.";
        else if (out_path && check_only)
            bad = "--check writes nothing, so it takes no --out.";
        else if (list_edits || action_count || q.kind >= 0 || q.where_count || q.columns || q.sort || q.csv || q.pls ||
                 q.compare || q.list_columns || save_name || run_name || delete_name || list_kept)
            bad = "Give --delete without --tables, --dump, --edit-fields, --search, --list-edits and the saved search "
                  "options.";
        if (bad) {
            free(actions);
            free(q.where);
            return usage(bad);
        }
    }
    if (check_only && !editing && !g_delete_count) {
        free(actions);
        free(q.where);
        return usage("--check checks the changes of --set and --move.");
    }
    if ((editing || out_path || list_edits) && !fix_db && !g_delete_count) {
        const char *bad = NULL;
        if (list_edits && (editing || out_path || save_path || db_path))
            bad = "Give --list-edits alone, with --schema if you like.";
        else if (out_path && !editing)
            bad = "--out names the new file or folder of --set and --move.";
        else if (out_path && check_only)
            bad = "--check writes nothing, so it takes no --out.";
        else if (!list_edits && save_path && db_path)
            bad = "Give --save or --database, not both.";
        else if (!list_edits && g_create_count && !db_path)
            bad = "--create makes a new row in a database: give --database. A save cannot take a new row.";
        else if (!list_edits && db_path && g_move_count)
            bad = "--move moves a player in a save. A database cannot take a move yet: edit his club in the game, "
                  "or move him in a save of the new game.";
        else if (!list_edits && !save_path && !db_path)
            bad = "--set needs --save or --database, and --move needs --save.";
        else if (action_count || q.kind >= 0 || q.where_count || q.columns || q.sort || q.csv || q.pls ||
                 q.compare || q.list_columns || save_name || run_name || delete_name || list_kept)
            bad = "Give --set and --move without --tables, --parts, --dump, --edit-fields, --search and the saved search options.";
        if (bad) {
            free(actions);
            free(q.where);
            return usage(bad);
        }
    }
    /* Saved searches. */
    if ((list_kept || delete_name) + !!save_name + !!run_name > 1 || (list_kept && delete_name)) {
        free(actions);
        free(q.where);
        return usage("Give one of --save-search, --run-search, --saved-searches and --delete-search.");
    }
    if (list_kept || delete_name) {
        free(actions);
        free(q.where);
        if (!(g_settings = settings_of(settings_given)))
            return 1;
        return list_kept ? list_saved(g_settings, format) : delete_saved(g_settings, delete_name);
    }
    if (save_name || run_name) {
        char err[2048];
        const char *bad = NULL;
        if (save_name && q.kind < 0)
            bad = "--save-search keeps the search that --search and its options give.";
        else if (save_name && (q.compare || q.list_columns || q.csv || q.pls))
            bad = "--save-search keeps --search with --where, --columns, --sort and --limit; not --compare, "
                  "--list-columns, --csv or --pls.";
        else if (run_name && (q.kind >= 0 || q.where_count || q.columns || q.sort || q.compare || q.list_columns))
            bad = "--run-search takes the filters, columns and sort of the saved search. Give --limit, --csv, --pls or "
                  "--format with it, or save the search again with --save-search.";
        if (!bad && save_name && saved_name_check(save_name, err, sizeof err))
            bad = err;
        if (bad) {
            free(actions);
            free(q.where);
            return usage(bad);
        }
        if (!(g_settings = settings_of(settings_given)) || saved_load(g_settings, &g_kept, err, sizeof err)) {
            if (g_settings)
                fprintf(stderr, "%s\n", err);
            free(actions);
            free(q.where);
            return 1;
        }
        if (run_name) {
            int at = saved_find(&g_kept, run_name);
            const char **where = at < 0 ? NULL : realloc(q.where, ((size_t)g_kept.items[at].where_count + 1) *
                                                                        sizeof *q.where);
            if (!where) {
                if (at < 0)
                    fprintf(stderr, "No saved search is called \"%s\". --saved-searches lists them.\n", run_name);
                else
                    fprintf(stderr, "Out of memory.\n");
                free(actions);
                free(q.where);
                return at < 0 ? 2 : 1;
            }
            q.where = where;
            const saved_search *kept_search = &g_kept.items[at];
            q.kind = kept_search->kind;
            q.where_count = 0;
            for (int k = 0; k < kept_search->where_count; k++)
                q.where[q.where_count++] = kept_search->where[k];
            q.columns = kept_search->columns;
            q.sort = kept_search->sort;
            if (!limit_given)
                q.limit = kept_search->limit;
            q.run_name = run_name;
        }
    }
    int searching = 0;
    for (int i = 0; i < action_count; i++)
        searching |= actions[i].kind == ACT_SEARCH;
    if (q.kind >= 0 && !searching)
        actions[action_count++].kind = ACT_SEARCH;
    if (q.kind < 0 && (q.where_count || q.columns || q.sort || q.csv || q.pls || q.limit >= 0 || q.compare ||
                       q.list_columns)) {
        free(actions);
       free(q.where);
        return usage("--where, --columns, --sort, --limit, --compare, --csv, --pls and --list-columns need --search.");
    }
    if (csv_format && q.kind < 0) {
        free(actions);
       free(q.where);
        return usage("--format csv is for --search.");
    }
    if (save_path && db_path) {
        free(actions);
        free(q.where);
        return usage("Give --save or --database, not both.");
    }
    if (action_count && !save_path && !db_path) {
        free(actions);
       free(q.where);
        return usage("--tables, --parts, --dump and --search need --save or --database.");
    }
    char err[1024];
    schema s;
    char *found = NULL;
    int builtin = schema_path && strcmp(schema_path, "built-in") == 0;
    if (!schema_path) {
        found = game_find();
        schema_path = found;
        if (found)
            fprintf(stderr, "Game: %s\n", found);
        else
            builtin = 1;
    }
    if (builtin) {
        if (!found)
            fprintf(stderr, "Using the built-in schema of Bosman Edition %s.\n", BOSMAN_BUILTIN_GAME_RELEASE);
        schema_path = "built-in";
    }
    int loaded = builtin ? schema_load_builtin(&s, err, sizeof err) : schema_load(schema_path, &s, err, sizeof err);
    if (loaded != SCHEMA_OK) {
        free(found);
        fprintf(stderr, "%s\n", err);
        free(actions);
        free(q.where);
        return 1;
    }
    if (check_db || fix_db) {
        int code = 0;
        char why[2048], written[4200];
        dbcheck_report r;
        if (check_db) {
            if (dbcheck_database(&s, check_db, &r, why, sizeof why)) {
                fprintf(stderr, "%s\n", why);
                code = 1;
            } else {
                code = dbcheck_print(stdout, &r, format == DUMP_TSV) ? 1 : r.count ? 3 : 0;
                dbcheck_report_free(&r);
            }
        } else {
            int tsv = format == DUMP_TSV;
            const char *hash = tsv ? "# " : "";
            int fixed = dbcheck_fix(&s, fix_db, out_path, stdout, tsv, written, sizeof written, &r, why, sizeof why);
            if (fixed == 1) {
                fprintf(stderr, "%s\nNo folder was written.\n", why);
                code = 1;
            } else if (fixed == 3) {
                printf("%sFixed database written to %s\n", hash, written);
                fprintf(stderr, "The new folder cannot be checked again: %s\n", why);
                code = 1;
            } else {
                if (fixed == 2)
                    printf("%sNothing to fix: the database has no fault that --fix-database mends. No folder was "
                           "written.\n", hash);
                else
                    printf("%sFixed database written to %s\n", hash, written);
                if (r.count) {
                    printf("%s%s", hash, fixed == 2 ? "Faults to fix by hand:\n" : "Faults of the new folder, to fix by hand:\n");
                    code = dbcheck_print(stdout, &r, format == DUMP_TSV);
                }
                code = code ? 1 : r.count ? 3 : 0;
                dbcheck_report_free(&r);
            }
        }
        if (fflush(stdout) != 0 && !code)
            code = 1;
        schema_free(&s);
        free(found);
        free(actions);
        free(q.where);
        return code;
    }
    if (g_delete_count) {
        int code = 0;
        char written[4200], why[2048], *notes = NULL;
        if (delete_database(&s, db_path, out_path, g_deletes, g_delete_count, check_only, stdout, &notes, written,
                            sizeof written, why, sizeof why)) {
            fprintf(stderr, "%s\n%s\n", why, check_only ? "Nothing was written: this was a check." : "No folder was written.");
            code = 1;
        } else if (check_only) {
            fputs(notes ? notes : "", stdout);
            printf("The deletes pass every check. Nothing was written: this was a check.\n");
        } else {
            printf("Database written to %s\n", written);
        }
        free(notes);
        if (fflush(stdout) != 0 && !code)
            code = 1;
        schema_free(&s);
        free(found);
        free(actions);
        free(q.where);
        return code;
    }
    if (list_edits || editing) {
        int code = 0;
        if (list_edits) {
            edit_list_fields(stdout, &s);
        } else if (check_only) {
            char why[2048], *notes = NULL;
            int failed = g_create_count
                             ? edit_database_create(&s, db_path, NULL, g_edits, g_edit_count, g_creates, g_create_count,
                                                    1, NULL, &notes, NULL, 0, why, sizeof why)
                             : edit_check(&s, db_path ? db_path : save_path, db_path != NULL, g_edits, g_edit_count,
                                          g_moves, g_move_count, &notes, why, sizeof why);
            if (failed) {
                fprintf(stderr, "%s\nNothing was written: this was a check.\n", why);
                code = 1;
            } else {
                fputs(notes, stdout);
                printf("The changes pass every check. Nothing was written: this was a check.\n");
            }
            free(notes);
        } else {
            char written[4200], why[2048];
            if (db_path) {
                if (edit_database_create(&s, db_path, out_path, g_edits, g_edit_count, g_creates, g_create_count, 0,
                                         stdout, NULL, written, sizeof written, why, sizeof why)) {
                    fprintf(stderr, "%s\nNo folder was written.\n", why);
                    code = 1;
                } else {
                    printf("Edited database written to %s\n", written);
                }
            } else if (edit_save(&s, save_path, out_path, g_edits, g_edit_count, g_moves, g_move_count, stdout,
                                 written, sizeof written, why, sizeof why)) {
                fprintf(stderr, "%s\nNo file was written.\n", why);
                code = 1;
            } else {
                printf("Edited save written to %s\n", written);
            }
        }
        if (fflush(stdout) != 0 && !code)
            code = 1;
        schema_free(&s);
        free(found);
        free(actions);
        free(q.where);
        return code;
    }
    if (!save_path && !db_path) {
        printf("%s: schema version %d, %d records, %d tables\n", schema_path, s.version, s.record_count,
               s.table_count);
        schema_free(&s);
        free(found);
        free(actions);
        free(q.where);
        return 0;
    }
    dataset d;
    int failed = save_path ? dataset_open_save(&d, &s, save_path, err, sizeof err)
                           : dataset_open_database(&d, &s, db_path, err, sizeof err);
    if (failed) {
        fprintf(stderr, "%s\n", err);
        schema_free(&s);
        free(found);
        free(actions);
        free(q.where);
        return 1;
    }
    if (!action_count)
        actions[action_count++].kind = ACT_TABLES;
    int code = 0;
    for (int i = 0; i < action_count && !code; i++) {
        switch (actions[i].kind) {
        case ACT_TABLES:
            list_tables(&d, format);
            break;
        case ACT_PARTS:
            if (!d.is_save) {
                fprintf(stderr, "--parts lists the parts of a save; a database has none.\n");
                code = 2;
                break;
            }
            list_parts(&d, format);
            break;
        case ACT_SEARCH:
            code = run_search(&d, &q, csv_format ? 2 : format == DUMP_TSV ? 1 : 0, save_path);
            break;
        case ACT_FIELDS: {
            edit_field *fields = NULL;
            int n = 0;
            if (edit_fields(&d, search_kind_from_name(actions[i].table), actions[i].row, &fields, &n, err,
                            sizeof err)) {
                fprintf(stderr, "%s\n", err);
                code = 1;
                break;
            }
            static const char *const KINDS[] = {"number", "rating", "date", "text", "row"};
            printf("table\trow\tfield\tkind\tmin\tmax\tnone\tvalue\tlocked\trule\n");
            for (int k = 0; k < n; k++)
                printf("%s\t%ld\t%s\t%s\t%lld\t%lld\t%d\t%s\t%s\t%s\n", fields[k].table, fields[k].row,
                       fields[k].field, KINDS[fields[k].kind], fields[k].min, fields[k].max, fields[k].none,
                       fields[k].value, fields[k].locked, fields[k].rule);
            free(fields);
            break;
        }
        case ACT_DUMP: {
            int t = dataset_find_table(&d, actions[i].table);
            if (t < 0) {
                fprintf(stderr, "The schema has no table %s. --tables lists the tables.\n", actions[i].table);
                code = 1;
            } else if (dump_row(stdout, &d, t, actions[i].row, format, err, sizeof err)) {
                fprintf(stderr, "%s\n", err);
                code = 1;
            }
            break;
        }
        }
    }
    if (save_name && !code) {
        /* The search ran, so its columns and filters fit this schema: keep it. */
        saved_search one;
        memset(&one, 0, sizeof one);
        one.name = (char *)save_name;
        one.kind = q.kind;
        one.where = (char **)q.where;
        one.where_count = q.where_count;
        one.columns = (char *)q.columns;
        one.sort = q.sort && *q.sort ? (char *)q.sort : NULL;
        one.limit = q.limit < 0 ? -1 : q.limit;
        if (saved_change(g_settings, &one, NULL, NULL, err, sizeof err)) {
            fprintf(stderr, "%s\n", err);
            code = 1;
        } else {
            char *path = saved_path(g_settings);
            printf("Saved search \"%s\" kept in %s\n", save_name, path ? path : g_settings);
            free(path);
        }
    }
    if (fflush(stdout) != 0 && !code)
        code = 1;
    dataset_close(&d);
    schema_free(&s);
    free(found);
    free(actions);
   free(q.where);
    return code;
}
