#include "inidoc.h"

#include <stdlib.h>

#include "test.h"

int main(void) {
    inidoc doc = {0};
    CHECK(inidoc_parse(&doc, "top = 1\n"
                             "; a comment\n"
                             "[a]\n"
                             "x = 1\n"
                             "y=two words  \n"
                             "\n"
                             "[b.1]\n"
                             "path = /dev/v4l/by-id/usb-X-video-index0 ; inline comment\n"
                             "[a]\n" // not next to the first [a], so a section of its own
                             "z = 3\n"));
    CHECK(doc.count == 4);
    CHECK_STR(doc.sections[0].name, "");
    CHECK_STR(inidoc_get(&doc.sections[0], "top"), "1");

    inidoc_section *a = inidoc_find(&doc, "a");
    CHECK(a && a->count == 2);
    CHECK_STR(inidoc_get(a, "y"), "two words");
    CHECK(inidoc_get(a, "z") == nullptr); // the second [a] is its own section
    CHECK_STR(inidoc_get(&doc.sections[3], "z"), "3");
    CHECK_STR(inidoc_get(inidoc_find(&doc, "b.1"), "path"), "/dev/v4l/by-id/usb-X-video-index0");

    inidoc_set(a, "x", "changed");
    inidoc_set(a, "new", "value");
    inidoc_unset(a, "y");
    inidoc_remove(&doc, 3);
    inidoc_add(&doc, "c");

    char *text = inidoc_serialize(&doc);
    CHECK_STR(text, "top = 1\n"
                    "\n[a]\nx = changed\nnew = value\n"
                    "\n[b.1]\npath = /dev/v4l/by-id/usb-X-video-index0\n"
                    "\n[c]\n");

    // Round trip. inih does not report sections without keys, so [c] is gone.
    inidoc again = {0};
    CHECK(inidoc_parse(&again, text));
    char *text2 = inidoc_serialize(&again);
    text[strlen(text) - strlen("\n[c]\n")] = '\0';
    CHECK_STR(text, text2);
    free(text);
    free(text2);
    inidoc_free(&again);
    inidoc_free(&doc);

    // A syntax error is reported, but the rest is read.
    inidoc bad = {0};
    CHECK(!inidoc_parse(&bad, "[s]\nno equals sign\nk = v\n"));
    CHECK_STR(inidoc_get(inidoc_find(&bad, "s"), "k"), "v");
    inidoc_free(&bad);
    return test_result();
}
