#include "textbuffer.h"

#include <algorithm>
#include <cstdio>

#include "utf8.h"
#include "fsutil.h"

namespace {
constexpr size_t kMaxUndo = 500;  // steps kept; the oldest go first
}

void TextBuffer::record(Edit kind) {
    // A word goes on while typing, and takes the spaces after it; the next
    // letter starts a new step. Deletions in a row are one step.
    const bool goesOn = (kind == Edit::Typing && last_ == Edit::Typing) ||
                        (kind == Edit::Space && (last_ == Edit::Typing || last_ == Edit::Space)) ||
                        (kind == Edit::Delete && last_ == Edit::Delete);
    if (!goesOn) {
        undo_.push_back(state());
        if (undo_.size() > kMaxUndo) undo_.erase(undo_.begin());
    }
    redo_.clear();
    last_ = kind;
}

void TextBuffer::restore(State s) {
    lines_ = std::move(s.lines);
    line_ = s.line;
    col_ = s.col;
    goalColumn_ = -1;
    last_ = Edit::None;
    modified_ = true;
}

bool TextBuffer::undo() {
    if (undo_.empty()) return false;
    redo_.push_back(state());
    State s = std::move(undo_.back());
    undo_.pop_back();
    restore(std::move(s));
    return true;
}

bool TextBuffer::redo() {
    if (redo_.empty()) return false;
    undo_.push_back(state());
    State s = std::move(redo_.back());
    redo_.pop_back();
    restore(std::move(s));
    return true;
}

void TextBuffer::insert(std::string_view text) {
    if (text.empty()) return;
    const bool spaces = text.find_first_not_of(' ') == std::string_view::npos;
    record(text.find('\n') != std::string_view::npos ? Edit::Other : spaces ? Edit::Space : Edit::Typing);
    size_t start = 0;
    while (start <= text.size()) {
        size_t nl = text.find('\n', start);
        std::string_view chunk = text.substr(start, nl == std::string_view::npos ? std::string_view::npos : nl - start);
        if (!chunk.empty()) {
            lines_[line_].insert(col_, chunk);
            col_ += chunk.size();
            modified_ = true;
        }
        if (nl == std::string_view::npos) break;
        breakNewline();
        start = nl + 1;
    }
    goalColumn_ = -1;
}

void TextBuffer::newline() {
    record(Edit::Other);  // each newline is a step of its own
    breakNewline();
}

void TextBuffer::breakNewline() {
    std::string rest = lines_[line_].substr(col_);
    lines_[line_].erase(col_);
    lines_.insert(lines_.begin() + line_ + 1, std::move(rest));
    ++line_;
    col_ = 0;
    goalColumn_ = -1;
    modified_ = true;
}

void TextBuffer::backspace() {
    goalColumn_ = -1;
    if (col_ == 0 && line_ == 0) return;  // nothing before the cursor
    record(Edit::Delete);
    if (col_ > 0) {
        size_t p = utf8::prev(lines_[line_], col_);
        lines_[line_].erase(p, col_ - p);
        col_ = p;
        modified_ = true;
    } else if (line_ > 0) {
        col_ = lines_[line_ - 1].size();
        lines_[line_ - 1] += lines_[line_];
        lines_.erase(lines_.begin() + line_);
        --line_;
        modified_ = true;
    }
}

void TextBuffer::deleteForward() {
    goalColumn_ = -1;
    if (col_ == lines_[line_].size() && line_ + 1 == (int)lines_.size()) return;  // nothing after it
    record(Edit::Delete);
    std::string& l = lines_[line_];
    if (col_ < l.size()) {
        l.erase(col_, utf8::next(l, col_) - col_);
        modified_ = true;
    } else if (line_ + 1 < (int)lines_.size()) {
        l += lines_[line_ + 1];
        lines_.erase(lines_.begin() + line_ + 1);
        modified_ = true;
    }
}

void TextBuffer::deleteLastLine() {
    if (lines_.size() == 1 && lines_[0].empty()) return;
    record(Edit::Other);
    if (lines_.size() > 1) lines_.pop_back();
    else if (lines_[0].empty()) return;
    else lines_[0].clear();
    modified_ = true;
    moveToEnd();
}

void TextBuffer::moveToEnd() {
    last_ = Edit::None;
    line_ = (int)lines_.size() - 1;
    col_ = lines_[line_].size();
    goalColumn_ = -1;
}

void TextBuffer::left() {
    last_ = Edit::None;
    goalColumn_ = -1;
    if (col_ > 0) col_ = utf8::prev(lines_[line_], col_);
    else if (line_ > 0) { --line_; col_ = lines_[line_].size(); }
}

void TextBuffer::right() {
    last_ = Edit::None;
    goalColumn_ = -1;
    if (col_ < lines_[line_].size()) col_ = utf8::next(lines_[line_], col_);
    else if (line_ + 1 < (int)lines_.size()) { ++line_; col_ = 0; }
}

void TextBuffer::moveVertical(int delta) {
    last_ = Edit::None;
    if (goalColumn_ < 0) goalColumn_ = (long)column();
    line_ = std::clamp(line_ + delta, 0, (int)lines_.size() - 1);
    col_ = utf8::offset(lines_[line_], (size_t)goalColumn_);
}

void TextBuffer::up() { moveVertical(-1); }
void TextBuffer::down() { moveVertical(1); }
void TextBuffer::pageUp(int n) { moveVertical(-n); }
void TextBuffer::pageDown(int n) { moveVertical(n); }
void TextBuffer::home() { col_ = 0; goalColumn_ = -1; last_ = Edit::None; }
void TextBuffer::end() { col_ = lines_[line_].size(); goalColumn_ = -1; last_ = Edit::None; }

size_t TextBuffer::column() const { return utf8::length(lines_[line_], col_); }

void TextBuffer::setText(std::string_view text) {
    lines_.assign(1, "");
    line_ = 0;
    col_ = 0;
    std::string clean;
    clean.reserve(text.size());
    for (char c : text)
        if (c != '\r') clean += c;
    insert(clean);
    line_ = 0;
    col_ = 0;
    modified_ = false;
    undo_.clear();  // new text: a fresh history
    redo_.clear();
    last_ = Edit::None;
}

std::string TextBuffer::text() const {
    std::string out;
    for (size_t i = 0; i < lines_.size(); ++i) {
        if (i) out += '\n';
        out += lines_[i];
    }
    return out;
}

bool TextBuffer::load(const std::string& path) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::string data;
    char buf[4096];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) data.append(buf, n);
    std::fclose(f);
    setText(data);
    return true;
}

bool TextBuffer::save(const std::string& path) {
    // Write to a temp file first so a crash mid-write can't eat the old file.
    std::string tmp = path + ".tmp";
    FILE* f = std::fopen(tmp.c_str(), "wb");
    if (!f) return false;
    std::string data = text();
    bool ok = std::fwrite(data.data(), 1, data.size(), f) == data.size();
    ok = (std::fclose(f) == 0) && ok;
    if (!ok) { std::remove(tmp.c_str()); return false; }
    if (!replaceFile(tmp, path)) {  // the old file is still there
        std::remove(tmp.c_str());
        return false;
    }
    modified_ = false;
    return true;
}
