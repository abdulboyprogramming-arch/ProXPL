#include "../include/formatter.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <sys/stat.h>

#ifdef _WIN32
#include <windows.h>
#include <io.h>
#define PATH_SEP '\\'
#else
#include <dirent.h>
#include <unistd.h>
#define PATH_SEP '/'
#endif

FormatConfig loadFormatConfig(const char* configPath) {
    FormatConfig cfg = {
        .indentSize = 4,
        .useTabs = false,
        .maxLineLength = 100,
        .sameLineBrace = true,
        .trailingComma = false,
        .sortImports = true
    };

    FILE* f = fopen(configPath ? configPath : ".proxfmt.pxcf", "r");
    if (!f) return cfg;

    char line[256];
    while (fgets(line, sizeof(line), f)) {
        char key[64], val[64];
        if (sscanf(line, " %63[^= ] = %63s", key, val) == 2) {
            if (strcmp(key, "indent_size") == 0) cfg.indentSize = atoi(val);
            else if (strcmp(key, "use_tabs") == 0) cfg.useTabs = (strcmp(val, "true") == 0);
            else if (strcmp(key, "max_line_length") == 0) cfg.maxLineLength = atoi(val);
            else if (strcmp(key, "brace_style") == 0) cfg.sameLineBrace = (strcmp(val, "same_line") == 0);
            else if (strcmp(key, "trailing_comma") == 0) cfg.trailingComma = (strcmp(val, "true") == 0);
            else if (strcmp(key, "sort_imports") == 0) cfg.sortImports = (strcmp(val, "true") == 0);
        }
    }
    fclose(f);
    return cfg;
}

static char* readFile(const char* path) {
    FILE* file = fopen(path, "rb");
    if (!file) return NULL;
    if (fseek(file, 0L, SEEK_END) != 0) { fclose(file); return NULL; }
    long size = ftell(file);
    if (size < 0) { fclose(file); return NULL; }
    rewind(file);
    size_t fileSize = (size_t)size;
    char* buffer = (char*)malloc(fileSize + 1);
    if (!buffer) { fclose(file); return NULL; }
    size_t bytesRead = fread(buffer, sizeof(char), fileSize, file);
    buffer[bytesRead] = '\0';
    fclose(file);
    return buffer;
}

static bool writeFile(const char* path, const char* content) {
    FILE* file = fopen(path, "wb");
    if (!file) return false;
    fputs(content, file);
    fclose(file);
    return true;
}

// Last significant (non-space/tab) character in the output so far,
// or 0 at output/line start.
static char fmtPrevSignificant(const char* out, size_t outIdx) {
    while (outIdx > 0 && (out[outIdx - 1] == ' ' || out[outIdx - 1] == '\t')) outIdx--;
    if (outIdx == 0) return 0;
    return out[outIdx - 1];
}

// Can this character end an operand? (for unary/binary disambiguation)
static bool fmtPrevOperandEnd(char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ||
           (c >= 'A' && c <= 'Z') || c == '_' || c == ')' || c == ']' ||
           c == '"' || c == '\'' || c == '`';
}

// Keywords after which +/- must be unary (`return -1`, `case -1:`).
static bool fmtPrevWordIsValueKeyword(const char* out, size_t outIdx) {
    while (outIdx > 0 && (out[outIdx - 1] == ' ' || out[outIdx - 1] == '\t')) outIdx--;
    size_t end = outIdx;
    size_t start = end;
    while (start > 0) {
        char c = out[start - 1];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_')) break;
        start--;
    }
    size_t len = end - start;
    if (len == 0) return false;
    static const char* kws[] = {"return", "case", "throw", "typeof"};
    for (size_t i = 0; i < sizeof(kws) / sizeof(kws[0]); i++) {
        if (strlen(kws[i]) == len && memcmp(out + start, kws[i], len) == 0) return true;
    }
    return false;
}

static bool appendFmtChar(char** out, size_t* outIdx, size_t* outCap, char c) {
    if (*outIdx + 2 > *outCap) {
        size_t newCap = (*outCap) * 2;
        char* grown = (char*)realloc(*out, newCap);
        if (!grown) return false;
        *out = grown;
        *outCap = newCap;
    }
    (*out)[(*outIdx)++] = c;
    return true;
}

// Append a single space unless the output already ends with
// whitespace (or is empty): spacing inserted by the operator pass
// and spacing collapsed from the input must never double up, which
// is what keeps formatting idempotent.
static bool appendFmtSpace(char** out, size_t* outIdx, size_t* outCap) {
    if (*outIdx > 0) {
        char last = (*out)[*outIdx - 1];
        if (last == ' ' || last == '\t' || last == '\n') return true;
    }
    return appendFmtChar(out, outIdx, outCap, ' ');
}

char* formatSource(const char* source, const FormatConfig* config) {
    if (!source) return NULL;
    FormatConfig cfg = config ? *config : loadFormatConfig(NULL);
    if (cfg.indentSize < 0) cfg.indentSize = 0;
    if (cfg.indentSize > 16) cfg.indentSize = 16;

    size_t srcLen = strlen(source);
    size_t outCap = srcLen * 2 + 1024;
    char* out = (char*)malloc(outCap);
    if (!out) return NULL;
    size_t outIdx = 0;

    int indentLevel = 0;
    int bracketDepth = 0; // '[' .. ']' nesting, for slice-colon spacing
    const char* p = source;
    bool atLineStart = true;
    bool inString = false;
    char strQuote = 0;
    bool inTemplate = false;
    bool inBlockComment = false;

    while (*p) {
        if (inBlockComment) {
            if (!appendFmtChar(&out, &outIdx, &outCap, *p)) { free(out); return NULL; }
            if (*p == '*' && *(p + 1) == '/') {
                p++;
                if (!appendFmtChar(&out, &outIdx, &outCap, *p)) { free(out); return NULL; }
                inBlockComment = false;
            }
            if (*p == '\n') atLineStart = true;
            else atLineStart = false;
            p++;
            continue;
        }

        if (inString) {
            if (!appendFmtChar(&out, &outIdx, &outCap, *p)) { free(out); return NULL; }
            if (*p == '\\' && *(p + 1)) {
                p++;
                if (!appendFmtChar(&out, &outIdx, &outCap, *p)) { free(out); return NULL; }
            } else if (*p == strQuote) {
                inString = false;
            }
            atLineStart = (*p == '\n');
            p++;
            continue;
        }

        if (inTemplate) {
            if (!appendFmtChar(&out, &outIdx, &outCap, *p)) { free(out); return NULL; }
            if (*p == '\\' && *(p + 1)) {
                p++;
                if (!appendFmtChar(&out, &outIdx, &outCap, *p)) { free(out); return NULL; }
            } else if (*p == '`') {
                inTemplate = false;
            }
            atLineStart = (*p == '\n');
            p++;
            continue;
        }

        // Leading whitespace on new line (runs before comments/strings/tokens)
        if (atLineStart) {
            while (*p == ' ' || *p == '\t') p++;
            if (*p == '\n') {
                if (!appendFmtChar(&out, &outIdx, &outCap, '\n')) { free(out); return NULL; }
                p++;
                continue;
            }
            if (*p == '\0') break;

            // A line whose first token closes a block dedents
            // for this line only. The brace itself is accounted
            // in the main loop below, so same-line {...} pairs
            // stay balanced instead of leaking one level.
            int level = indentLevel;
            if (*p == '}' && level > 0) level--;

            int spaces = level * cfg.indentSize;
            if (cfg.useTabs) {
                for (int i = 0; i < level; i++) {
                    if (!appendFmtChar(&out, &outIdx, &outCap, '\t')) { free(out); return NULL; }
                }
            } else {
                for (int i = 0; i < spaces; i++) {
                    if (!appendFmtChar(&out, &outIdx, &outCap, ' ')) { free(out); return NULL; }
                }
            }
            atLineStart = false;
        }

        if (*p == '"' || *p == '\'') {
            inString = true;
            strQuote = *p;
            if (!appendFmtChar(&out, &outIdx, &outCap, *p++)) { free(out); return NULL; }
            continue;
        }

        if (*p == '`') {
            inTemplate = true;
            if (!appendFmtChar(&out, &outIdx, &outCap, *p++)) { free(out); return NULL; }
            continue;
        }

        // Block comments
        if (*p == '/' && *(p + 1) == '*') {
            inBlockComment = true;
            if (!appendFmtChar(&out, &outIdx, &outCap, *p++)) { free(out); return NULL; }
            if (!appendFmtChar(&out, &outIdx, &outCap, *p++)) { free(out); return NULL; }
            continue;
        }

        // Line comments
        if (*p == '/' && *(p + 1) == '/') {
            while (*p && *p != '\n') {
                if (!appendFmtChar(&out, &outIdx, &outCap, *p++)) { free(out); return NULL; }
            }
            continue;
        }

        if (*p == '{') {
            if (!appendFmtChar(&out, &outIdx, &outCap, '{')) { free(out); return NULL; }
            indentLevel++;
            p++;
            continue;
        }

        if (*p == '}') {
            if (!appendFmtChar(&out, &outIdx, &outCap, '}')) { free(out); return NULL; }
            if (indentLevel > 0) indentLevel--;
            p++;
            continue;
        }

        if (*p == '\n') {
            if (!appendFmtChar(&out, &outIdx, &outCap, '\n')) { free(out); return NULL; }
            atLineStart = true;
            p++;
            continue;
        }

        if (*p == ' ' || *p == '\t') {
            // Collapse internal whitespace runs to one space.
            // (Line-leading whitespace is re-emitted above;
            // trailing whitespace before a newline is dropped.
            // Strings/comments/templates never reach this path.)
            const char* q = p;
            while (*q == ' ' || *q == '\t') q++;
            char prevSig = fmtPrevSignificant(out, outIdx);
            bool beforePunct = *q == ',' || *q == ';' || *q == ':' || *q == '.' ||
                               *q == ')' || *q == ']' || *q == '}';
            bool afterOpener = prevSig == '(' || prevSig == '[' || prevSig == '{';
            if (*q != '\n' && *q != '\0' && *q != '\r' && !beforePunct && !afterOpener && prevSig != 0) {
                if (!appendFmtSpace(&out, &outIdx, &outCap)) { free(out); return NULL; }
            }
            p = q;
            continue;
        }

        if (*p == '[') bracketDepth++;
        else if (*p == ']' && bracketDepth > 0) bracketDepth--;

        // Operator spacing. Maximal-munch token assembly mirrors the
        // lexer (++/--, **, <<, &&, ??, ?., compound assignments),
        // so tokenization can never change meaning. Strings,
        // templates, and comments never reach this path.
        {
            char oc = *p;
            if (oc == ',' || oc == ';' || oc == ':' || oc == '?' || oc == '!' || oc == '~' ||
                oc == '+' || oc == '-' || oc == '*' || oc == '/' || oc == '%' || oc == '=' ||
                oc == '<' || oc == '>' || oc == '&' || oc == '|' || oc == '^') {
                if (oc == ',' || oc == ';') {
                    if (!appendFmtChar(&out, &outIdx, &outCap, oc)) { free(out); return NULL; }
                    char nx = p[1];
                    if (nx && nx != '\n' && nx != '\r' && nx != ')' && nx != ']' && nx != '}' &&
                        !(oc == ';' && nx == ';')) {
                        if (!appendFmtSpace(&out, &outIdx, &outCap)) { free(out); return NULL; }
                    }
                    p++;
                    continue;
                }
                if (oc == ':') {
                    if (!appendFmtChar(&out, &outIdx, &outCap, ':')) { free(out); return NULL; }
                    // Tight inside [...] so slices stay xs[1:3];
                    // spaced elsewhere (dicts, labels, ternaries).
                    char nx = p[1];
                    if (bracketDepth == 0 && nx && nx != '\n' && nx != '\r') {
                        if (!appendFmtSpace(&out, &outIdx, &outCap)) { free(out); return NULL; }
                    }
                    p++;
                    continue;
                }

                char prev = fmtPrevSignificant(out, outIdx);
                char n1 = p[1];
                char n2 = p[2];
                bool binary = false;
                bool tight = false;
                int oplen = 1;
                if ((oc == '+' || oc == '-') && n1 == '=') { oplen = 2; binary = true; }
                else if (oc == '-' && n1 == '>') { oplen = 2; binary = true; }
                else if (oc == '=' && n1 == '>') { oplen = 2; binary = true; }
                else if ((oc == '+' || oc == '-') && n1 == oc) { oplen = 2; tight = true; }
                else if (oc == '?' && n1 == '.') { oplen = 2; tight = true; }
                else if (oc == '?' && n1 == '?') { oplen = 2; binary = true; }
                else if (oc == '*' && n1 == '*') { oplen = (n2 == '=') ? 3 : 2; binary = true; }
                else if (oc == '*' && n1 == '=') { oplen = 2; binary = true; }
                else if (oc == '/' && n1 == '=') { oplen = 2; binary = true; }
                else if (oc == '%' && n1 == '=') { oplen = 2; binary = true; }
                else if (oc == '=' && n1 == '=') { oplen = 2; binary = true; }
                else if (oc == '<' && n1 == '<') { oplen = (n2 == '=') ? 3 : 2; binary = true; }
                else if (oc == '>' && n1 == '>') { oplen = (n2 == '=') ? 3 : 2; binary = true; }
                else if (oc == '<' && n1 == '=') { oplen = 2; binary = true; }
                else if (oc == '>' && n1 == '=') { oplen = 2; binary = true; }
                else if (oc == '&' && (n1 == '&' || n1 == '=')) { oplen = 2; binary = true; }
                else if (oc == '|' && (n1 == '|' || n1 == '=')) { oplen = 2; binary = true; }
                else if (oc == '^' && n1 == '=') { oplen = 2; binary = true; }
                else if (oc == '!' && n1 == '=') { oplen = 2; binary = true; }
                else if (oc == '!' || oc == '~') { tight = true; }
                else if (oc == '+' || oc == '-') {
                    binary = fmtPrevOperandEnd(prev) &&
                             !fmtPrevWordIsValueKeyword(out, outIdx);
                }
                else { binary = true; }

                if (binary && !tight) {
                    if (!appendFmtSpace(&out, &outIdx, &outCap)) { free(out); return NULL; }
                }
                for (int oi = 0; oi < oplen; oi++) {
                    if (!appendFmtChar(&out, &outIdx, &outCap, p[oi])) { free(out); return NULL; }
                }
                p += oplen;
                if (binary && !tight) {
                    char nx = *p;
                    if (nx && nx != '\n' && nx != '\r') {
                        if (!appendFmtSpace(&out, &outIdx, &outCap)) { free(out); return NULL; }
                    }
                }
                continue;
            }
        }

        if (!appendFmtChar(&out, &outIdx, &outCap, *p++)) { free(out); return NULL; }
    }

    out[outIdx] = '\0';
    return out;
}

static bool isDirectory(const char* path) {
    struct stat s;
    if (stat(path, &s) == 0) {
        return S_ISDIR(s.st_mode) != 0;
    }
    return false;
}

static bool hasExtension(const char* path, const char* ext) {
    const char* dot = strrchr(path, '.');
    return dot && strcmp(dot, ext) == 0;
}

int formatPath(const char* path, bool checkOnly, const FormatConfig* config) {
    if (!path) return 0;

    if (!isDirectory(path)) {
        if (!hasExtension(path, ".prox") && !hasExtension(path, ".px")) {
            return 0;
        }
        char* source = readFile(path);
        if (!source) return 0;
        char* formatted = formatSource(source, config);
        if (!formatted) { free(source); return 0; }
        bool modified = (strcmp(source, formatted) != 0);
        if (modified) {
            if (checkOnly) {
                printf("[FMT CHECK] %s needs formatting.\n", path);
            } else {
                writeFile(path, formatted);
                printf("[FMT] Formatted %s\n", path);
            }
        }
        free(source);
        free(formatted);
        return modified ? 1 : 0;
    }

#ifdef _WIN32
    char searchPath[MAX_PATH];
    snprintf(searchPath, sizeof(searchPath), "%s\\*", path);
    WIN32_FIND_DATAA findData;
    HANDLE hFind = FindFirstFileA(searchPath, &findData);
    int changes = 0;
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            if (strcmp(findData.cFileName, ".") == 0 || strcmp(findData.cFileName, "..") == 0)
                continue;
            char subPath[MAX_PATH];
            snprintf(subPath, sizeof(subPath), "%s\\%s", path, findData.cFileName);
            changes += formatPath(subPath, checkOnly, config);
        } while (FindNextFileA(hFind, &findData));
        FindClose(hFind);
    }
    return changes;
#else
    DIR* dir = opendir(path);
    if (!dir) return 0;
    struct dirent* entry;
    int changes = 0;
    while ((entry = readdir(dir)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0)
            continue;
        char subPath[1024];
        snprintf(subPath, sizeof(subPath), "%s/%s", path, entry->d_name);
        changes += formatPath(subPath, checkOnly, config);
    }
    closedir(dir);
    return changes;
#endif
}
