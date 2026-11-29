#pragma once

// Obsidian's Bases, Qt-free: the expression language of .base files (filters, formulas) and the evaluation of a
// view (rows, columns, sorting, groups, limit, summaries). Behaviour follows Obsidian 1.15 as observed: loose
// equality between numbers and numeric text, dates with durations ("1 day"), "Cannot find function" errors shown
// in the cell, and so on.

#include "markdown/JsonCanvas.h"

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace bases {

struct Value {
    enum class Type { Null, Bool, Number, String, Date, Duration, List, Link, File, Object, Error };
    Type type = Type::Null;
    bool boolean = false;
    double number = 0;      // Number; Date and Duration: milliseconds (dates in local time, from 1970)
    bool hasTime = false;   // Date: shown with its time
    std::u16string text;    // String, Error's message; Link: the target as written
    int file = -1;          // File; Link: the file it resolves to (-1 if none)
    std::vector<Value> list;
    std::vector<std::pair<std::u16string, Value>> object;

    static Value null() { return {}; }
    static Value fromBool(bool b);
    static Value fromNumber(double n);
    static Value fromString(std::u16string s);
    static Value fromDate(double ms, bool hasTime);
    static Value error(std::u16string message);
    bool isError() const { return type == Type::Error; }
};

struct File {
    std::u16string path;     // from the root, with the extension: "books/Dune.md"
    std::u16string name;     // "Dune.md"
    std::u16string basename; // "Dune"
    std::u16string folder;   // "books" ("" at the root)
    std::u16string ext;      // "md"
    double size = 0;
    double ctime = 0, mtime = 0; // milliseconds, local time
    std::vector<std::pair<std::u16string, Value>> properties; // the front matter, typed
    std::vector<std::u16string> tags;  // front matter and inline, without '#'
    std::vector<std::u16string> links; // as written ("Frank Herbert", "../x.md")
    std::vector<int> linkTargets;      // resolved, by file index (-1: none); filled by the context
};

struct Context {
    std::vector<File> files;
    double now = 0;      // milliseconds, local time
    int thisFile = -1;   // the base file itself (`this`), if it's among the files
    // Resolves a link target to a file index; the default compares paths and basenames.
    std::function<int(std::u16string_view target, int from)> resolve;

    void resolveLinks(); // fills linkTargets and the backlinks
    std::vector<std::vector<int>> backlinks; // by file
};

// Typed front matter values: "[[Note]]" is a link, dates and numbers by their look (as Obsidian infers them).
Value propertyValue(const std::vector<std::u16string> &values, bool list, std::u16string_view type);

// Days and times.
double dateFromParts(int year, int month, int day, int hour = 0, int minute = 0, int second = 0, int ms = 0);
bool parseDate(std::u16string_view text, double *ms, bool *hasTime);

// How a value is shown in a cell.
std::u16string display(const Value &value, const Context &context);

struct Column {
    std::u16string id;    // "file.name", "formula.ppr", "note.rating" (written "rating" in the file)
    std::u16string label; // the display name
};

struct Row {
    int file = -1;
    std::vector<Value> cells; // by column
};

struct Group {
    Value key; // Null when the view isn't grouped
    std::vector<Row> rows;
};

struct ViewResult {
    std::u16string type = u"table"; // table, cards, list
    std::u16string name;
    std::vector<Column> columns;
    std::vector<Group> groups;
    std::vector<std::u16string> summaries; // by column: shown below it, empty when none
    std::u16string imageProperty;          // cards: the property giving the cover image
    int total = 0;                         // rows before the limit
    std::u16string error;                  // the file couldn't be used (not a mapping...)
};

// The names of the views (at least one: a base without views shows a table of everything).
std::vector<std::u16string> viewNames(const json::Value &base);
// `thisFile`: the file `this` names (a note embedding the base); -1: the context's.
ViewResult run(const json::Value &base, int view, const Context &context, int thisFile = -1);

// Evaluates one expression for one file (the tests; formula previews).
Value evaluate(std::u16string_view expression, const json::Value &base, int file, const Context &context, int thisFile = -1);

// "rating" and "note.rating" are the same property; file. and formula. ids stay as they are.
std::u16string normalizedId(std::u16string_view id);

} // namespace bases
