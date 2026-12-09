/* The command line, with no screens. See README.md, "Command line".
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#include "cli.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dataset.h"
#include "dump.h"
#include "schema.h"
#include "text.h"
#include "version.h"

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#endif

static const char USAGE[] =
    "Usage: bosman-editor --schema <schema.json or game folder> [--save <file> | --database <folder>]\n"
    "                     [--format text|tsv] [--tables] [--parts] [--dump <table> <row>]...\n"
    "       bosman-editor --version\n"
    "\n"
    "  --schema    the schema.json of the game release, or the game folder that holds it\n"
    "  --save      a saved game (.sav)\n"
    "  --database  a database folder (the folder that holds index.dat)\n"
    "  --tables    lists each table with its rows\n"
    "  --parts     lists the parts of the save\n"
    "  --dump      prints one row of a table, field by field\n"
    "  --format    text (the default) or tsv\n"
    "The app only reads. It never changes a save or a database.\n";

typedef enum { ACT_TABLES, ACT_PARTS, ACT_DUMP } action_kind;

typedef struct {
    action_kind kind;
    const char *table;
    long row;
} action;

static int usage(const char *what) {
    fprintf(stderr, "%s\n\n%s", what, USAGE);
    return 2;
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
            return 0;
        } else if (strcmp(a, "--help") == 0 || strcmp(a, "-h") == 0) {
            printf("Bosman Editor %s\n\n%s", BOSMAN_VERSION, USAGE);
            free(actions);
            return 0;
        } else if (strcmp(a, "--schema") == 0 && more >= 1) {
            schema_path = argv[++i];
        } else if (strcmp(a, "--save") == 0 && more >= 1) {
            save_path = argv[++i];
        } else if (strcmp(a, "--database") == 0 && more >= 1) {
            db_path = argv[++i];
        } else if (strcmp(a, "--format") == 0 && more >= 1) {
            const char *f = argv[++i];
            if (strcmp(f, "tsv") == 0)
                format = DUMP_TSV;
            else if (strcmp(f, "text") == 0)
                format = DUMP_TEXT;
            else {
                free(actions);
                return usage("--format is text or tsv.");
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
                return usage("--dump needs a table name and a row number.");
            }
            actions[action_count].kind = ACT_DUMP;
            actions[action_count].table = argv[i + 1];
            actions[action_count].row = row;
            action_count++;
            i += 2;
        } else {
            char what[512];
            snprintf(what, sizeof what, "Unknown or incomplete option: %s", a);
            free(actions);
            return usage(what);
        }
    }
    if (!schema_path) {
        free(actions);
        return usage("--schema is needed.");
    }
    if (save_path && db_path) {
        free(actions);
        return usage("Give --save or --database, not both.");
    }
    if (action_count && !save_path && !db_path) {
        free(actions);
        return usage("--tables, --parts and --dump need --save or --database.");
    }
    char err[1024];
    schema s;
    if (schema_load(schema_path, &s, err, sizeof err) != SCHEMA_OK) {
        fprintf(stderr, "%s\n", err);
        free(actions);
        return 1;
    }
    if (!save_path && !db_path) {
        printf("%s: schema version %d, %d records, %d tables\n", schema_path, s.version, s.record_count,
               s.table_count);
        schema_free(&s);
        free(actions);
        return 0;
    }
    dataset d;
    int failed = save_path ? dataset_open_save(&d, &s, save_path, err, sizeof err)
                           : dataset_open_database(&d, &s, db_path, err, sizeof err);
    if (failed) {
        fprintf(stderr, "%s\n", err);
        schema_free(&s);
        free(actions);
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
    return code;
}
