// weather: the forecast for a place. A header (the place, when it was
// updated), now (an icon, the temperature, the sky in words and the
// details), the next hours (with their temperatures as a line) and the
// next days. Icons are drawn from MET's symbol codes: a sun or moon,
// clouds, rain, sleet, snow, thunder and fog, in the theme's colours.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "common.h"

namespace fam {

namespace {

std::vector<Pt> circle(float cx, float cy, float r) { return rounded({(int)(cx - r), (int)(cy - r), (int)(2 * r), (int)(2 * r)}, r); }

std::string degrees(float t) {
    if (std::isnan(t)) return "\xE2\x80\x93";  // –
    char buf[16];
    std::snprintf(buf, sizeof buf, "%d\xC2\xB0", (int)std::lround(t));
    return buf;
}

std::string mm(float v) {
    char buf[16];
    std::snprintf(buf, sizeof buf, v < 9.95f ? "%.1f" : "%.0f", v);
    return buf;
}

Color rainColor(const Palette& p) { return ink(p.btn[2], p); }
Color sunColor(const Palette& p) { return p.btn[3]; }

}  // namespace

void weatherIcon(Gfx& g, Rect r, const std::string& symbol, const Palette& p, Color) {
    const float s = (float)std::min(r.w, r.h), x0 = r.x + (r.w - s) / 2, y0 = r.y + (r.h - s) / 2;
    auto X = [&](float f) { return x0 + f * s; };
    auto Y = [&](float f) { return y0 + f * s; };
    const std::string base = symbol.substr(0, symbol.find('_'));
    const bool night = symbol.find("_night") != std::string::npos;
    auto has = [&](const char* w) { return base.find(w) != std::string::npos; };
    const bool thunder = has("thunder"), fog = has("fog"), showers = has("showers");
    const bool rain = has("rain"), sleet = has("sleet"), snow = has("snow");
    const bool wet = rain || sleet || snow;
    const int intensity = has("light") ? 1 : has("heavy") ? 3 : 2;
    // How much sky shows: clear, fair (a small cloud), partly cloudy and
    // showers (a cloud over the sun), or overcast.
    const bool sky = has("clearsky") || has("fair") || has("partlycloudy") || showers;
    const int clouds = has("clearsky") ? 0 : has("fair") ? 1 : (has("partlycloudy") || showers) ? 2 : 3;
    if (symbol.empty()) return;

    // The sun or the moon.
    if (sky) {
        const bool alone = clouds == 0;
        const float cx = alone ? 0.5f : 0.36f, cy = alone ? 0.5f : 0.36f, rad = alone ? 0.22f : 0.17f;
        if (night) {
            fillPoly(g, circle(X(cx), Y(cy), rad * s), mix(p.text, p.muted, 0.25f));
            fillPoly(g, circle(X(cx - rad * 0.3f), Y(cy - rad * 0.25f), rad * 0.22f * s), mix(p.text, p.muted, 0.6f));
            fillPoly(g, circle(X(cx + rad * 0.35f), Y(cy + rad * 0.3f), rad * 0.15f * s), mix(p.text, p.muted, 0.6f));
        } else {
            const Color c = sunColor(p);
            for (int i = 0; i < 8; ++i) {
                const float a = i * 0.785398f, in = rad * 1.35f, out = rad * 1.75f;
                strokePoly(g, {{X(cx) + std::cos(a) * in * s, Y(cy) + std::sin(a) * in * s},
                               {X(cx) + std::cos(a) * out * s, Y(cy) + std::sin(a) * out * s}},
                           std::max(2.0f, s * 0.045f), c, false);
            }
            fillPoly(g, circle(X(cx), Y(cy), rad * s), c);
        }
    }

    // The cloud: three puffs on a rounded base, darker when it brings
    // thunder or heavy weather.
    if (clouds > 0 && !(fog && !wet)) {
        const bool small = clouds == 1;
        const float k = small ? 0.62f : 1.0f, ox = small ? 0.36f : 0.0f, oy = small ? 0.3f : (wet ? -0.08f : 0.0f);
        Color c = mix(p.text, p.muted, 0.35f);
        if (thunder || intensity == 3) c = mix(p.muted, p.raised, 0.3f);
        else if (clouds == 3) c = mix(p.text, p.muted, 0.55f);
        auto CX = [&](float f) { return X(ox + f * k); };
        auto CY = [&](float f) { return Y(oy + f * k); };
        fillPoly(g, circle(CX(0.34f), CY(0.58f), 0.15f * k * s), c);
        fillPoly(g, circle(CX(0.52f), CY(0.47f), 0.2f * k * s), c);
        fillPoly(g, circle(CX(0.7f), CY(0.6f), 0.14f * k * s), c);
        fillPoly(g, rounded({(int)CX(0.2f), (int)CY(0.56f), (int)(0.64f * k * s), (int)(0.18f * k * s)}, 0.09f * k * s), c);
    }

    // What falls from it.
    if (wet) {
        const int n = intensity + 1;
        const float y = 0.76f, w = std::max(2.0f, s * 0.05f);
        for (int i = 0; i < n; ++i) {
            const float fx = 0.3f + (n == 1 ? 0.2f : i * 0.4f / (n - 1));
            const bool flake = snow || (sleet && i % 2 == 1);
            if (flake) {
                const float rr = 0.045f * s;
                const Color c = mix(p.text, rainColor(p), 0.15f);
                for (int a = 0; a < 3; ++a) {
                    const float an = a * 1.0472f;
                    strokePoly(g, {{X(fx) - std::cos(an) * rr, Y(y + 0.07f) - std::sin(an) * rr},
                                   {X(fx) + std::cos(an) * rr, Y(y + 0.07f) + std::sin(an) * rr}},
                               std::max(1.5f, s * 0.025f), c, false);
                }
            } else {
                strokePoly(g, {{X(fx + 0.03f), Y(y)}, {X(fx - 0.03f), Y(y + 0.14f)}}, w, rainColor(p), false);
            }
        }
    }
    if (thunder) {
        const Color c = sunColor(p);
        fillPoly(g, {{X(0.56f), Y(0.6f)}, {X(0.45f), Y(0.8f)}, {X(0.53f), Y(0.8f)}}, c);
        fillPoly(g, {{X(0.53f), Y(0.76f)}, {X(0.47f), Y(0.98f)}, {X(0.62f), Y(0.74f)}, {X(0.55f), Y(0.74f)}}, c);
    }
    if (fog) {
        const Color c = mix(p.text, p.muted, 0.45f);
        for (int i = 0; i < 3; ++i) {
            const float y = (wet ? 0.3f : 0.32f) + i * 0.16f, inset = i == 1 ? 0.08f : 0.16f;
            fillPoly(g, rounded({(int)X(inset), (int)Y(y), (int)((1 - 2 * inset) * s), (int)(0.08f * s)}, 0.04f * s), c);
        }
    }
}

void weatherScene(Gfx& g, Rect r, const WeatherView& v, const Palette& P) {
    Font& title = g.font(P.bold, 34), &small = g.font(P.mono, 19), &smallB = g.font(P.bold, 19);
    // The header: the place, its position among the places, the status.
    int x = r.x;
    x += g.draw(title, x, r.y, v.place.empty() ? "weather" : v.place, ink(P.letters, P));
    if (!v.where.empty()) g.draw(small, x + 16, r.y + title.lineH() - small.lineH() - 4, v.where, P.muted);
    if (!v.status.empty()) {
        const int sw = std::min(Gfx::measure(small, v.status), r.w / 2);
        if (sw < Gfx::measure(small, v.status)) skins::layoutNote("weather: the status is cut short");
        g.draw(small, r.x + r.w - sw, r.y + title.lineH() - small.lineH() - 4, fitWidth(small, v.status, sw),
               v.problem ? ink(P.commands, P) : P.muted);
    }
    const int top = r.y + title.lineH() + 14;
    if (!v.has) {
        Font& f = g.font(P.mono, 24);
        int y = top + 20;
        for (const std::string& l : fitLines(f, v.empty, r.w, 6)) {
            g.draw(f, r.x, y, l, P.text);
            y += f.lineH() + 6;
        }
        return;
    }

    // Rows: now, the hours, the days. Each has a size it would like and the
    // least it can be drawn in; when even the least doesn't fit, whole rows
    // go (the days first, then the hours) rather than a squeezed one.
    const int avail = r.y + r.h - top;
    constexpr int nowMin = 60, gapHours = 6, gapDays = 8;
    // The days: a name, an icon, the temperatures and the rain.
    Font& dayNameF = g.font(P.mono, 19), &dayTempF = g.font(P.bold, 22);
    const int dayRest = 10 + dayNameF.lineH() + 4 + 4 + dayTempF.lineH() + 2 + small.lineH();
    const int daysMin = dayRest + 30;  // an icon of 26 px at least, as below
    int daysH = std::max(std::clamp(avail * 30 / 100, 118, 160), daysMin);
    // The hours: the time, an icon (28 px at least), a band for the
    // temperature line (24 px at least), and a row at their foot for sunrise
    // and sunset (always there, so the layout stays put as they come and go).
    Font& sunF = g.font(P.bold, 15);
    const int glyphR = 6, sunRowH = sunF.lineH() + 6;
    const int hoursFixed = 8 + small.lineH() + 2 + 6 + smallB.lineH() + 6 + sunRowH;  // all but icon and band
    const int hoursMin = hoursFixed + 28 + 24;
    int hoursH = std::max(std::clamp(avail * 28 / 100, 110, 150) + sunRowH, hoursMin);
    bool showHours = true, showDays = true;
    auto nowLeft = [&] {
        return avail - (showHours ? hoursH + gapHours : 0) - (showDays ? daysH + gapDays : 0) - 6;
    };
    if (nowLeft() < nowMin) daysH = daysMin, hoursH = hoursMin;
    if (nowLeft() < nowMin) {
        showDays = false;
        skins::layoutNote("weather: no room for the days");
        hoursH = std::max(std::clamp(avail * 28 / 100, 110, 150) + sunRowH, hoursMin);
        if (nowLeft() < nowMin) hoursH = hoursMin;
    }
    if (nowLeft() < nowMin) {
        showHours = false;
        skins::layoutNote("weather: no room for the hours");
    }
    const int nowH = std::max(nowMin, nowLeft());
    const Color rule = mix(P.raised, P.bg, 0.3f);

    // Now.
    {
        const int icon = std::clamp(nowH, 60, 170);
        weatherIcon(g, {r.x - icon / 12, top, icon, icon}, v.symbol, P, P.bg);
        Font& big = g.font(P.bold, std::clamp(nowH * 55 / 100, 40, 104));
        const int tx = r.x + icon + 18;
        const std::string t = degrees(v.temp);
        g.draw(big, tx, top + std::max(0, (nowH - big.lineH() - 34) / 2), t, P.text);
        Font& sf = g.font(P.mono, std::clamp(nowH / 6, 18, 26));
        g.draw(sf, tx, top + std::max(0, (nowH - big.lineH() - 34) / 2) + big.lineH(), v.summary, mix(P.text, P.muted, 0.3f));
        // The details, in a column at the right.
        const int dx = r.x + r.w * 56 / 100;
        // As many as fit at 22 px apart at least.
        const int rows = std::clamp(nowH / 22, 1, std::max(1, (int)v.details.size()));
        if (rows < (int)v.details.size())
            skins::layoutNote("weather: " + std::to_string(rows) + " of " + std::to_string(v.details.size()) + " details fit");
        const int pitch = std::min(36, nowH / rows);
        Font& lf = g.font(P.mono, std::clamp(pitch * 6 / 10, 16, 22)), &vf = g.font(P.bold, std::clamp(pitch * 6 / 10, 16, 22));
        int y = top + std::max(0, (nowH - rows * pitch) / 2);
        for (int i = 0; i < rows && i < (int)v.details.size(); ++i) {
            const auto& [label, value] = v.details[i];
            g.draw(lf, dx, y, label, P.muted);
            g.draw(vf, dx + lf.cellW() * 11, y, value, P.text);
            y += pitch;
        }
    }

    // The hours: time, icon, and the temperature on a line through them.
    int y = top + nowH + gapHours;
    if (showHours) g.fill({r.x, y, r.w, 1}, rule);
    {
        const int n = showHours ? std::min((int)v.hours.size(), std::max(1, r.w / 84)) : 0;
        if (n > 0) {
            const int cw = r.w / n;
            const int icon = std::clamp(std::min(hoursH * 30 / 100, hoursH - hoursFixed - 24), 28, 48);
            const int ty = y + 8, iy = ty + small.lineH() + 2, band = iy + icon + 6;
            const int foot = y + hoursH - sunRowH;  // the hours' bottom, above the sun row
            const int bandH = foot - band - smallB.lineH() - 6;  // 24 px at least, by hoursMin
            float lo = 1e9f, hi = -1e9f;
            for (int i = 0; i < n; ++i)
                if (!std::isnan(v.hours[i].temp)) lo = std::min(lo, v.hours[i].temp), hi = std::max(hi, v.hours[i].temp);
            auto tempY = [&](float t) {
                return band + (hi - lo < 0.5f ? bandH / 2 : (int)((hi - t) / (hi - lo) * bandH));
            };
            // Sunrise and sunset: a line where it falls between the hours,
            // under everything else, then a sun on the horizon at the foot
            // with an arrow (up or down) and the time.
            const int labelY = y + hoursH - sunF.lineH() - 1, horizon = labelY + sunF.lineH() - 4;
            std::vector<std::pair<int, const WeatherView::Sun*>> suns;
            for (const WeatherView::Sun& s : v.sun)
                if (s.at >= 0 && s.at <= n - 1) suns.push_back({r.x + cw / 2 + (int)std::lround(s.at * cw), &s});
            for (const auto& [sx, s] : suns) g.fill({sx - 1, iy, 2, labelY - 2 - iy}, withAlpha(sunColor(P), 110));
            std::vector<Pt> line;
            for (int i = 0; i < n; ++i)
                if (!std::isnan(v.hours[i].temp)) line.push_back({(float)(r.x + i * cw + cw / 2), (float)tempY(v.hours[i].temp) + smallB.lineH() / 2.0f});
            if (line.size() > 1) strokePoly(g, line, 2, withAlpha(ink(P.letters, P), 150), false);
            for (int i = 0; i < n; ++i) {
                const WeatherView::Hour& h = v.hours[i];
                const int cx = r.x + i * cw + cw / 2;
                g.drawCentered(small, cx, ty, h.time, P.muted);
                weatherIcon(g, {cx - icon / 2, iy, icon, icon}, h.symbol, P, P.bg);
                if (!std::isnan(h.temp)) {
                    const std::string t = degrees(h.temp);
                    const int tw = Gfx::measure(smallB, t) + 8, yy = tempY(h.temp);
                    g.fill({cx - tw / 2, yy, tw, smallB.lineH()}, withAlpha(P.bg, 200));
                    g.drawCentered(smallB, cx, yy, t, P.text);
                }
                if (!std::isnan(h.precip) && h.precip >= 0.05f) {
                    const int bh = std::clamp((int)(h.precip * 6), 2, 22);
                    g.fill({cx - cw / 2 + 6, foot - bh, cw - 12, bh}, withAlpha(rainColor(P), 110));
                    Font& pf = g.font(P.mono, 15);
                    g.drawCentered(pf, cx, foot - bh - pf.lineH() - 1, mm(h.precip), rainColor(P));
                }
            }
            for (const auto& [sx, s] : suns) {
                const Color c = sunColor(P);
                std::vector<Pt> half;  // the sun's upper half, on the horizon
                for (int k = 0; k <= 12; ++k) {
                    const float a = (float)M_PI * k / 12;
                    half.push_back({sx + glyphR * std::cos(a), horizon - glyphR * std::sin(a)});
                }
                fillPoly(g, half, c);
                g.fill({sx - glyphR - 4, horizon, 2 * glyphR + 8, 2}, c);
                // The arrow, above the sun: up at sunrise, down at sunset.
                const float ay = (float)(horizon - glyphR - 2), d = s->rise ? -1.0f : 1.0f, tip = s->rise ? ay - 7 : ay;
                fillPoly(g, {{(float)sx, tip}, {sx + 4.5f, tip - d * 6}, {sx - 4.5f, tip - d * 6}}, c);
                // The time beside it, on the right (the left at the edge).
                const int tw = Gfx::measure(sunF, s->time), right = sx + glyphR + 8;
                g.draw(sunF, right + tw <= r.x + r.w ? right : sx - glyphR - 8 - tw, labelY, s->time, c);
            }
        }
    }

    // The days.
    if (!showDays) return;
    if (showHours) y += hoursH + gapDays;
    g.fill({r.x, y, r.w, 1}, rule);
    {
        const int n = std::min((int)v.days.size(), std::max(1, r.w / 120));
        if (n < std::min(5, (int)v.days.size())) skins::layoutNote("weather: only " + std::to_string(n) + " days fit");
        if (n > 0) {
            const int cw = r.w / n;
            Font& nf = dayNameF, &tf = dayTempF, &mf = g.font(P.mono, 22);
            const int icon = std::clamp(std::min(daysH * 36 / 100, daysH + 4 - dayRest), 26, 58);
            for (int i = 0; i < n; ++i) {
                const WeatherView::Day& d = v.days[i];
                const int cx = r.x + i * cw + cw / 2;
                int yy = y + 10;
                g.drawCentered(i == 0 ? g.font(P.bold, 19) : nf, cx, yy, d.name, i == 0 ? P.text : P.muted);
                yy += nf.lineH() + 4;
                weatherIcon(g, {cx - icon / 2, yy, icon, icon}, d.symbol, P, P.bg);
                yy += icon + 4;
                const std::string hi = degrees(d.max), lo = degrees(d.min);
                const int w = Gfx::measure(tf, hi) + 10 + Gfx::measure(mf, lo);
                const int hx = cx - w / 2;
                g.draw(tf, hx, yy, hi, P.text);
                g.draw(mf, hx + Gfx::measure(tf, hi) + 10, yy, lo, P.muted);
                yy += tf.lineH() + 2;
                if (d.precip >= 0.05f)
                    g.drawCentered(small, cx, yy, mm(d.precip) + " mm", rainColor(P));
            }
        }
    }
}

}  // namespace fam

// weather needs nothing from the skins but their panel and layout.
void Skin::weather(Gfx& g, Rect, const WeatherView& v) {
    const Rect content = appPanel(g, "weather", v.hints);
    fam::weatherScene(g, content, v, fam::palette());
}
