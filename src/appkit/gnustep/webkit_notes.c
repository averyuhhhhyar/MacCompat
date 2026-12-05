// SPDX-License-Identifier: GPL-3.0-or-later
#include "webkit_notes.h"

#include <libxml/HTMLparser.h>

#include <string.h>

struct Notes
{
    LogicNotesAppend append;
    void* context;
    size_t written;
    char separator;
};

static xmlParserErrors reject_resource(void* context, const char* url, const char* public_id,
                                       xmlResourceType type, xmlParserInputFlags flags,
                                       xmlParserInputPtr* input)
{
    (void)context;
    (void)url;
    (void)public_id;
    (void)type;
    (void)flags;
    *input = NULL;
    return XML_IO_EACCES;
}

static bool append_text(struct Notes* notes, const char* text)
{
    const char* const whitespace = " \t\r\n\f";
    while (*text)
    {
        const size_t spaces = strspn(text, whitespace);
        if (spaces)
        {
            if (!notes->separator)
            {
                notes->separator = ' ';
            }
            text += spaces;
            continue;
        }
        const size_t length = strcspn(text, whitespace);
        const bool separate = notes->written != 0 && notes->separator != 0;
        if (length + separate > logic_notes_output_limit - notes->written)
        {
            return false;
        }
        if (separate)
        {
            notes->append(notes->context, &notes->separator, 1);
        }
        notes->append(notes->context, text, length);
        notes->written += length + separate;
        notes->separator = 0;
        text += length;
    }
    return true;
}

static bool tag_in(const xmlNode* node, const char* const* names)
{
    for (; *names; ++names)
    {
        if (xmlStrEqual(node->name, (const xmlChar*)*names))
        {
            return true;
        }
    }
    return false;
}

static bool flatten(struct Notes* notes, const xmlNode* node, unsigned depth)
{
    static const char* const ignored[] = {"head",   "script", "style", "template", "noscript",
                                          "iframe", "object", "svg",   "title",    NULL};
    static const char* const blocks[] = {"p",  "div", "li", "br", "pre", "blockquote", "tr",
                                         "h1", "h2",  "h3", "h4", "h5",  "h6",         NULL};
    if (depth > 96)
    {
        return false;
    }
    for (; node; node = node->next)
    {
        if (node->type == XML_TEXT_NODE && node->content &&
            !append_text(notes, (const char*)node->content))
        {
            return false;
        }
        if (node->type != XML_ELEMENT_NODE || tag_in(node, ignored))
        {
            continue;
        }
        const bool block = tag_in(node, blocks);
        if (block)
        {
            notes->separator = '\n';
        }
        if ((xmlStrEqual(node->name, (const xmlChar*)"li") && !append_text(notes, "- ")) ||
            !flatten(notes, node->children, depth + 1))
        {
            return false;
        }
        if (block)
        {
            notes->separator = '\n';
        }
    }
    return true;
}

bool logic_compat_extract_html_notes(const char* bytes, size_t length, LogicNotesAppend append,
                                     void* context)
{
    if (length == 0)
    {
        return true;
    }
    if (!bytes || length > logic_notes_input_limit || memchr(bytes, '\0', length))
    {
        return false;
    }
    htmlParserCtxtPtr parser = htmlNewParserCtxt();
    if (!parser)
    {
        return false;
    }
    xmlCtxtSetResourceLoader(parser, reject_resource, NULL);
    htmlDocPtr document =
        htmlCtxtReadMemory(parser, bytes, (int)length, NULL, "UTF-8",
                           HTML_PARSE_NODEFDTD | HTML_PARSE_NOERROR | HTML_PARSE_NOWARNING);
    struct Notes notes = {.append = append, .context = context, .written = 0, .separator = 0};
    const bool loaded = document && flatten(&notes, xmlDocGetRootElement(document), 0);
    xmlFreeDoc(document);
    htmlFreeParserCtxt(parser);
    return loaded;
}
