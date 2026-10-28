#include "inidoc.h"

#include <ini.h>
#include <stdlib.h>
#include <string.h>

#include "util.h"

static int on_entry(void *user, const char *section, const char *key, const char *value) {
    inidoc *doc = user;
    inidoc_section *s = doc->count ? &doc->sections[doc->count - 1] : nullptr;
    if (!s || strcmp(s->name, section) != 0)
        s = inidoc_add(doc, section);
    inidoc_set(s, key, value);
    return 1;
}

bool inidoc_parse(inidoc *doc, const char *text) {
    return ini_parse_string(text, on_entry, doc) == 0;
}

typedef struct {
    char *buf;
    size_t len, cap;
} strbuf;

static void put(strbuf *b, const char *s) {
    size_t n = strlen(s);
    if (b->len + n + 1 > b->cap) {
        b->cap = (b->len + n + 1) * 2;
        b->buf = xrealloc(b->buf, b->cap);
    }
    memcpy(b->buf + b->len, s, n + 1);
    b->len += n;
}

char *inidoc_serialize(const inidoc *doc) {
    strbuf b = {0};
    put(&b, "");
    for (int i = 0; i < doc->count; i++) {
        const inidoc_section *s = &doc->sections[i];
        if (b.len)
            put(&b, "\n");
        if (*s->name) {
            put(&b, "[");
            put(&b, s->name);
            put(&b, "]\n");
        }
        // Never indent: inih reads an indented line as the continuation of the previous value.
        for (int j = 0; j < s->count; j++) {
            put(&b, s->entries[j].key);
            put(&b, " = ");
            put(&b, s->entries[j].value);
            put(&b, "\n");
        }
    }
    return b.buf;
}

void inidoc_section_free(inidoc_section *s) {
    for (int i = 0; i < s->count; i++) {
        free(s->entries[i].key);
        free(s->entries[i].value);
    }
    free(s->entries);
    free(s->name);
    *s = (inidoc_section){0};
}

void inidoc_free(inidoc *doc) {
    for (int i = 0; i < doc->count; i++)
        inidoc_section_free(&doc->sections[i]);
    free(doc->sections);
    *doc = (inidoc){0};
}

inidoc_section *inidoc_find(inidoc *doc, const char *name) {
    for (int i = 0; i < doc->count; i++)
        if (strcmp(doc->sections[i].name, name) == 0)
            return &doc->sections[i];
    return nullptr;
}

inidoc_section *inidoc_add(inidoc *doc, const char *name) {
    if (doc->count == doc->cap) {
        doc->cap = doc->cap ? doc->cap * 2 : 8;
        doc->sections = xrealloc(doc->sections, (size_t)doc->cap * sizeof *doc->sections);
    }
    inidoc_section *s = &doc->sections[doc->count++];
    *s = (inidoc_section){.name = xstrdup(name)};
    return s;
}

void inidoc_remove(inidoc *doc, int index) {
    inidoc_section_free(&doc->sections[index]);
    memmove(&doc->sections[index], &doc->sections[index + 1],
            (size_t)(doc->count - index - 1) * sizeof *doc->sections);
    doc->count--;
}

static inidoc_entry *find_entry(const inidoc_section *s, const char *key) {
    for (int i = 0; i < s->count; i++)
        if (strcmp(s->entries[i].key, key) == 0)
            return &s->entries[i];
    return nullptr;
}

const char *inidoc_get(const inidoc_section *s, const char *key) {
    inidoc_entry *e = find_entry(s, key);
    return e ? e->value : nullptr;
}

void inidoc_set(inidoc_section *s, const char *key, const char *value) {
    inidoc_entry *e = find_entry(s, key);
    if (e) {
        free(e->value);
        e->value = xstrdup(value);
        return;
    }
    if (s->count == s->cap) {
        s->cap = s->cap ? s->cap * 2 : 8;
        s->entries = xrealloc(s->entries, (size_t)s->cap * sizeof *s->entries);
    }
    s->entries[s->count++] = (inidoc_entry){xstrdup(key), xstrdup(value)};
}

void inidoc_unset(inidoc_section *s, const char *key) {
    inidoc_entry *e = find_entry(s, key);
    if (!e)
        return;
    free(e->key);
    free(e->value);
    int i = (int)(e - s->entries);
    memmove(e, e + 1, (size_t)(s->count - i - 1) * sizeof *e);
    s->count--;
}
