/* The command line, with no screens. See README.md, "Command line".
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#include "cli.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dataset.h"
#include "dump.h"
#include "files.h"
#include "schema.h"
#include "search.h"
#include "text.h"
#include "version.h"

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#else
#include <sys/stat.h>
#endif

static const char USAGE[] =
    "Usage: bosman-editor --schema <schema.json or game folder> [--save <file> | --database <folder>]\n"
    "                     [--format text|tsv|csv] [--tables] [--parts] [--dump <table> <row>]...\n"
    "       bosman-editor --schema <...> --save <file> --search player|staff|team [--where <filter>]...\n"
    "                     [--columns <list>] [--sort <list>] [--limit <n>] [--csv <file>]\n"
    "       bosman-editor --schema <...> --save <file> --search player --compare <row> <row> [--columns <list>]\n"
    "       bosman-editor --version\n"
    "\n"
    "  --schema        the schema.json of the game release, or the game folder that holds it\n"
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
    "  --list-columns  lists the columns of the search\n"
    "  --format        text (the default), tsv or csv\n"
    "The app only reads. It never changes a save or a database.\n";

typedef enum { ACT_TABLES, ACT_PARTS, ACT_DUMP, ACT_SEARCH } action_kind;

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
    const char *columns, *sort, *csv;
    long limit;
    int compare;
    long compare_rows[2];
    int list_columns;
} search_request;

static int ends_with(const char *s, const char *end) {
    size_t n = strlen(s), m = strlen(end);
    if (n < m)
        return 0;
    for (size_t i = 0; i < m; i++)
        if (tolower((unsigned char)s[n - m + i]) != tolower((unsigned char)end[i]))
            return 0;
    return 1;
}

/* Whether two paths name one file (the same device and file number). On Windows the names are compared. */
static int same_file(const char *a, const char *b) {
    if (!b)
        return 0;
#ifdef _WIN32
    return _stricmp(a, b) == 0;
#else
    struct stat x, y;
    return stat(a, &x) == 0 && stat(b, &y) == 0 && x.st_dev == y.st_dev && x.st_ino == y.st_ino;
#endif
}

static int run_search(dataset *d, const search_request *q, int format, const char *save_path) {
    char err[1024];
    search s;
    if (search_open(&s, d, (search_kind)q->kind, err, sizeof err)) {
        fprintf(stderr, "%s\n", err);
        return 1;
    }
    table_format tf = format == 2 ? TABLE_CSV : format == 1 ? TABLE_TSV : TABLE_TEXT;
    search_column *cols = NULL;
    int count = 0, code = 0;
    if (q->list_columns) {
        if (search_columns_all(&s, &cols, &count, err, sizeof err)) {
            fprintf(stderr, "%s\n", err);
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
        fprintf(stderr, "%s\n", err);
        return 2;
    }
    int shown = count;
    FILE *out = stdout, *csv_file = NULL;
    char written[1200] = "";
    if (q->csv) {
        if (!ends_with(q->csv, ".csv") || same_file(q->csv, save_path)) {
            fprintf(stderr, "--csv %s: give a file name that ends in .csv. The app does not write over a save, a "
                            "game file or a schema file.\n", q->csv);
            search_columns_free(cols, count);
            return 2;
        }
        tf = TABLE_CSV;
    }
    if (q->compare) {
        if (search_compare_check(&s, q->compare_rows[0], q->compare_rows[1], err, sizeof err)) {
            fprintf(stderr, "%s\n", err);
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
            fprintf(stderr, "%s\n", err);
    } else {
        search_filter *filters = calloc((size_t)q->where_count + 1, sizeof *filters);
        int filter_count = 0;
        search_result r;
        if (!filters) {
            code = 1;
        }
        for (int i = 0; i < q->where_count && !code; i++) {
            if (search_filter_parse(&s, q->where[i], &cols, &count, &filters[filter_count], err, sizeof err)) {
                fprintf(stderr, "%s\n", err);
                code = 2;
            } else {
                filter_count++;
            }
        }
        if (!code && (code = search_run(&s, cols, count, filters, filter_count, q->sort, q->limit, &r, err,
                                        sizeof err)) != 0)
            fprintf(stderr, "%s\n", err);
        if (!code) {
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
    for (int i = 0; i < d->schema->table_count; i++) {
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
        if (format == DUMP_TSV)
            printf("%s\t%ld\t%s\t%s\n", t->table->name, t->rows, t->record->name, from);
        else
            printf("%-20s %9ld  %-20s %s\n", t->table->name, t->rows, t->record->name, from);
    }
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

int cli_main(int argc, char **argv) {
    const char *schema_path = NULL, *save_path = NULL, *db_path = NULL;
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
    if (!actions)
        return 1;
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
        } else if (strcmp(a, "--list-columns") == 0) {
            q.list_columns = 1;
        } else if ((strcmp(a, "--limit") == 0 && more >= 1) || (strcmp(a, "--compare") == 0 && more >= 2)) {
            int n = a[2] == 'l' ? 1 : 2;
            for (int k = 0; k < n; k++) {
                char *end;
                errno = 0;
                long v = strtol(argv[i + 1 + k], &end, 10);
                if (*end || !argv[i + 1 + k][0] || errno || v < 0) {
                    free(actions);
                   free(q.where);
                    return usage(n == 1 ? "--limit needs a number of 0 or more." : "--compare needs two row numbers.");
                }
                if (n == 1)
                    q.limit = v;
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
    int searching = 0;
    for (int i = 0; i < action_count; i++)
        searching |= actions[i].kind == ACT_SEARCH;
    if (q.kind >= 0 && !searching)
        actions[action_count++].kind = ACT_SEARCH;
    if (q.kind < 0 && (q.where_count || q.columns || q.sort || q.csv || q.limit >= 0 || q.compare || q.list_columns)) {
        free(actions);
       free(q.where);
        return usage("--where, --columns, --sort, --limit, --compare, --csv and --list-columns need --search.");
    }
    if (csv_format && q.kind < 0) {
        free(actions);
       free(q.where);
        return usage("--format csv is for --search.");
    }
    if (!schema_path) {
        free(actions);
        free(q.where);
        return usage("--schema is needed.");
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
    if (schema_load(schema_path, &s, err, sizeof err) != SCHEMA_OK) {
        fprintf(stderr, "%s\n", err);
        free(actions);
        free(q.where);
        return 1;
    }
    if (!save_path && !db_path) {
        printf("%s: schema version %d, %d records, %d tables\n", schema_path, s.version, s.record_count,
               s.table_count);
        schema_free(&s);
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
    if (fflush(stdout) != 0 && !code)
        code = 1;
    dataset_close(&d);
    schema_free(&s);
    free(actions);
   free(q.where);
    return code;
}
