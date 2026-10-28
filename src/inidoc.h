// An INI file as an ordered document, so that a rewrite keeps keys and sections the app does
// not know. Parsing is done by inih; comments are not kept. No I/O.
//
// Section names should be unique: inih does not report where a section starts, so two
// sections with the same name in a row are read as one, and a section without keys is lost.
#ifndef INIDOC_H
#define INIDOC_H

typedef struct {
    char *key;
    char *value;
} inidoc_entry;

typedef struct {
    char *name; // "" for keys before the first section header
    inidoc_entry *entries;
    int count, cap;
} inidoc_section;

typedef struct {
    inidoc_section *sections;
    int count, cap;
} inidoc;

// Parses text into an empty document. Returns false on a syntax error; the lines that could be
// read are kept either way.
bool inidoc_parse(inidoc *doc, const char *text);

// Returns the file text. The caller frees it.
char *inidoc_serialize(const inidoc *doc);

void inidoc_free(inidoc *doc);

// The first section with this name, or nullptr.
inidoc_section *inidoc_find(inidoc *doc, const char *name);

// Appends a new, empty section. The pointer is valid until the next add or remove.
inidoc_section *inidoc_add(inidoc *doc, const char *name);

void inidoc_remove(inidoc *doc, int index);

// nullptr if the key is not set.
const char *inidoc_get(const inidoc_section *s, const char *key);

// Replaces the value if the key exists, appends it otherwise.
void inidoc_set(inidoc_section *s, const char *key, const char *value);

void inidoc_unset(inidoc_section *s, const char *key);

// Frees the entries of a section that is not part of a document.
void inidoc_section_free(inidoc_section *s);

#endif
