// Markdown syntax highlighting for the text preview in files: the source is
// kept as written (markers and all), coloured with the page's own colours.
#pragma once
#include <string_view>
#include <vector>

#include "gemini/gemtext.h"

namespace md {

// One Text line per source line, with spans for headings, list and quote
// markers, code (fenced and inline), links, emphasis, rules and front matter.
std::vector<gem::Line> highlight(std::string_view text);

// Files whose names end in .md or .markdown (any case).
bool isMarkdownName(std::string_view name);

}  // namespace md
