// IRC, drawn the same in every skin (in its palette): the buffers as tabs,
// the buffer's name and topic, its lines, and the message being typed.
#include <algorithm>
#include <string>

#include "common.h"

namespace fam {

Color nickColor(const std::string& nick, const Palette& p) {
    uint32_t h = 2166136261u;  // FNV-1a
    for (char c : nick) h = (h ^ (uint8_t)std::tolower((unsigned char)c)) * 16777619u;
    return ink(p.btn[h % 8], p);
}

namespace {

// The tabs: as many as fit, keeping the current one in view.
void tabs(Gfx& g, Rect r, const ChatView& v, const Palette& P) {
    Font& f = g.font(P.mono, 18), &fb = g.font(P.bold, 18);
    const int h = r.h, pad = 12, gap = 6;
    std::vector<int> w;
    int cur = 0;
    for (size_t i = 0; i < v.tabs.size(); ++i) {
        const ChatView::Tab& t = v.tabs[i];
        int tw = Gfx::measure(t.current ? fb : f, t.name) + 2 * pad;
        if (t.unread > 0) tw += Gfx::measure(f, std::to_string(t.unread)) + 14;
        w.push_back(tw);
        if (t.current) cur = (int)i;
    }
    // The first tab shown: back from the current one while they fit.
    int first = cur, used = w.empty() ? 0 : w[cur];
    while (first > 0 && used + w[first - 1] + gap <= r.w * 2 / 3) used += w[--first] + gap;
    int x = r.x;
    if (first > 0) x += g.draw(f, x, r.y + (h - f.lineH()) / 2, "\xE2\x80\xB9 ", P.muted);  // ‹
    for (size_t i = first; i < v.tabs.size(); ++i) {
        const ChatView::Tab& t = v.tabs[i];
        if (x + w[i] > r.x + r.w) {
            g.draw(f, r.x + r.w - Gfx::measure(f, "\xE2\x80\xBA"), r.y + (h - f.lineH()) / 2, "\xE2\x80\xBA", P.muted);
            break;
        }
        if (t.current) {
            g.fill({x, r.y, w[i], h}, P.raised);
            g.fill({x, r.y + h - 3, w[i], 3}, P.letters);
        }
        Color c = t.current ? P.text : t.off ? mix(P.muted, P.bg, 0.4f) : t.server ? P.muted : P.text;
        if (!t.current && t.unread == 0 && !t.server) c = mix(P.text, P.muted, 0.6f);
        int tx = x + pad;
        tx += g.draw(t.current ? fb : f, tx, r.y + (h - f.lineH()) / 2, t.name, c);
        if (t.unread > 0) {
            const std::string n = std::to_string(t.unread);
            const int bw = Gfx::measure(f, n) + 10, by = r.y + 5;
            const Color bc = t.highlight ? P.commands : P.letters;
            g.fill({tx + 6, by, bw, h - 10}, bc);
            g.draw(f, tx + 11, by + (h - 10 - f.lineH()) / 2, n, P.dark);
        }
        x += w[i] + gap;
    }
}

struct Row {
    int line;
    std::string text;
    bool first;
};

}  // namespace

void chatScene(Gfx& g, Rect r, const ChatView& v, const Palette& P) {
    // The tabs, then the buffer's name, topic and status.
    const int tabH = 32;
    tabs(g, {r.x, r.y, r.w, tabH}, v, P);
    Font& head = g.font(P.bold, 22), &small = g.font(P.mono, 18);
    int y = r.y + tabH + 10;
    int hx = r.x;
    if (!v.target.empty()) hx += g.draw(head, hx, y, v.target, ink(P.letters, P)) + 16;
    const int sw = v.status.empty() ? 0 : Gfx::measure(small, v.status);
    if (sw) g.draw(small, r.x + r.w - sw, y + (head.lineH() - small.lineH()) / 2, v.status, P.muted);
    if (!v.topic.empty())
        g.draw(small, hx, y + (head.lineH() - small.lineH()) / 2,
               fitWidth(small, v.topic, r.x + r.w - hx - sw - 24), P.muted);
    y += head.lineH() + 8;
    g.fill({r.x, y, r.w, 1}, P.raised);
    y += 8;

    Font& f = g.font(P.mono, 21), &fb = g.font(P.bold, 21);
    const int cw = std::max(1, f.cellW()), lh = f.lineH() + 3;

    // The input at the bottom: one to three rows, as the message grows.
    const int inputCols = std::max(10, (r.w - 2 * cw) / cw);
    const int inputRows = std::clamp((int)v.input.layout(inputCols).rows.size(), 1, 3);
    const int inputY = r.y + r.h - inputRows * lh;
    g.fill({r.x, inputY - 9, r.w, 1}, P.raised);
    g.draw(fb, r.x, inputY, ">", ink(P.letters, P));
    const Rect field{r.x + 2 * cw, inputY, r.w - 2 * cw, inputRows * lh};
    int topRow = v.layout ? v.layout->inputTop : 0;
    document(g, field, v.input, P, DocStyle{&f, lh, 3, false}, topRow);
    if (v.layout) v.layout->inputTop = topRow;
    if (v.input.empty() && !v.input.tap->hasPending() && !v.placeholder.empty())
        g.draw(f, field.x + cw, inputY + (lh - f.lineH()) / 2, fitWidth(f, v.placeholder, field.w - cw),
               mix(P.muted, P.bg, 0.3f));

    // The lines: time, nick (right-aligned in its column), text wrapped after.
    const int bottom = inputY - 18;
    const int page = std::max(1, (bottom - y) / lh);
    const int timeW = Gfx::measure(f, "00:00") + cw;
    constexpr int kNickCols = 11;
    const int nickX = r.x + timeW, textX = nickX + (kNickCols + 1) * cw;
    const int cols = std::max(10, (r.x + r.w - textX) / cw);
    std::vector<Row> rows;  // newest first
    const std::vector<ChatView::Line>& lines = v.lines ? *v.lines : std::vector<ChatView::Line>{};
    const int want = v.scroll + page + 1;  // one more, partly shown while scrolling
    int i = (int)lines.size() - 1;
    for (; i >= 0 && (int)rows.size() < want; --i) {
        const ChatView::Line& l = lines[i];
        std::string text = l.text;
        if (l.kind == ChatView::Line::Action || l.kind == ChatView::Line::Event) text = l.nick + " " + text;
        std::vector<std::string> wrapped = wrapCells(text, cols);
        for (int k = (int)wrapped.size() - 1; k >= 0; --k) rows.push_back({i, wrapped[k], k == 0});
    }
    if (v.layout) {
        v.layout->page = page;
        v.layout->maxScroll = i < 0 ? std::max(0, (int)rows.size() - page) : (int)rows.size() + 1000;
    }
    const int maxScroll = std::max(0, (int)rows.size() - page);
    const int scroll = std::min(v.scroll, maxScroll);
    const int shift = scroll < maxScroll ? (int)(std::clamp(v.scroll == scroll ? v.scrollFrac : 0.0f, 0.0f, 1.0f) * lh) : 0;
    if (lines.empty()) {
        g.draw(small, r.x, y, "nothing here yet", P.muted);
        return;
    }
    // Drawn from the bottom up, moved down by the part of a row scrolled,
    // inside the lines' area.
    const SDL_Rect clip{r.x - 4, y - 2, r.w + 8, bottom - y + 2};
    SDL_RenderSetClipRect(g.sdl(), &clip);
    int ry = bottom - lh + shift;
    for (int k = scroll; k < (int)rows.size() && ry > y - lh; ++k, ry -= lh) {
        const Row& row = rows[k];
        const ChatView::Line& l = lines[row.line];
        if (l.highlight) {
            g.fill({r.x, ry, r.w, lh}, mix(P.bg, P.caps, P.light ? 0.25f : 0.14f));
            g.fill({r.x, ry, 3, lh}, P.caps);
        }
        Color tc = P.text;
        switch (l.kind) {
            case ChatView::Line::Event: tc = P.muted; break;
            case ChatView::Line::Error: tc = ink(P.commands, P); break;
            case ChatView::Line::Info: tc = mix(P.text, P.muted, 0.35f); break;
            default: break;
        }
        const int ty = ry + (lh - f.lineH()) / 2;
        g.printWide(f, textX, ty, row.text, tc);
        if (!row.first) continue;
        if (l.unreadMark && k + 1 < (int)rows.size()) {
            g.fill({r.x, ry - 1, r.w, 2}, P.caps);
            const std::string t = "new";
            const int w = Gfx::measure(small, t) + 12;
            g.fill({r.x + r.w - w, ry - small.lineH() / 2 - 2, w, small.lineH() + 2}, P.caps);
            g.draw(small, r.x + r.w - w + 6, ry - small.lineH() / 2 - 1, t, P.dark);
        }
        g.draw(f, r.x, ty, l.time, P.muted);
        std::string nick;
        Color nc = l.self ? ink(P.letters, P) : nickColor(l.nick, P);
        bool bold = false;
        switch (l.kind) {
            case ChatView::Line::Message: nick = l.nick, bold = true; break;
            case ChatView::Line::Action: nick = "*"; break;
            case ChatView::Line::Notice: nick = "-" + l.nick + "-"; break;
            case ChatView::Line::Event: nick = "\xE2\x80\x94", nc = P.muted; break;  // —
            case ChatView::Line::Error: nick = "!", nc = ink(P.commands, P), bold = true; break;
            case ChatView::Line::Info: nick = l.nick.empty() ? "\xC2\xB7" : l.nick, nc = P.muted; break;
        }
        if ((int)utf8::length(nick) > kNickCols) nick = nick.substr(0, utf8::offset(nick, kNickCols - 1)) + "\xE2\x80\xA6";
        Font& nf = bold ? fb : f;
        g.printWide(nf, nickX + (kNickCols - (int)utf8::length(nick)) * cw, ty, nick, nc);
    }
    SDL_RenderSetClipRect(g.sdl(), nullptr);
    if (scroll > 0) {  // how far up, at the bottom right
        const std::string t = "\xE2\x86\x93 " + std::to_string(scroll);
        const int w = Gfx::measure(small, t) + 16;
        g.fill({r.x + r.w - w, bottom - small.lineH() - 6, w, small.lineH() + 6}, P.raised);
        g.draw(small, r.x + r.w - w + 8, bottom - small.lineH() - 3, t, P.text);
    }
}

}  // namespace fam
