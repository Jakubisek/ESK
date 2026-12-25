#ifndef DOCS_H
#define DOCS_H

#include <stddef.h>

/**
    @file
    The help documents (the markdown files in docs), built into the game (tools/embed_docs.awk): each one its
    markdown lines, as the files have them (less the notes for developers). Everything about
    showing them is the engine's and the render's (see render/markdown.h).
*/

/**
    A document: its markdown, one line per string.
*/
typedef struct {
    const char *const *lines;
    size_t count;
} doc_t;

/// docs/controls.md: how to play: the keys, the menu, worlds, modes and score, rewinding, proofs
extern const doc_t DOC_CONTROLS;

/// docs/rules.md: the rules, in short
extern const doc_t DOC_RULES;

/// docs/rules-full.md: the rules in every detail, with examples
extern const doc_t DOC_RULES_FULL;

#endif // DOCS_H
