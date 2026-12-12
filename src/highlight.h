// Syntax highlighting for the text preview in files: the source is kept as
// written (markers and all), coloured with the page's own colours.
#pragma once
#include <string_view>
#include <vector>

#include "gemini/gemtext.h"

namespace hl {

enum class Lang { None, Markdown, Gemtext, Config, Log, Diff };

// The format of a file, by its name (extension, any case): .md/.markdown,
// .gmi/.gemini, .ini/.conf/.cfg/.toml/.properties/.env (and .gitconfig,
// .editorconfig), .log, .diff/.patch. None for anything else.
Lang langFor(std::string_view path);

// One Text line per source line, with spans for the format's parts. None is
// plain text (gem::parsePlain, which keeps ANSI colours).
std::vector<gem::Line> highlight(Lang lang, std::string_view text);

}  // namespace hl
