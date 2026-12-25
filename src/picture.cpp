#include "picture.h"
#include <algorithm>

using Microsoft::WRL::ComPtr;

namespace {

struct Colours { D2D1_COLOR_F back, ink, soft, line, pipe, slow; };

Colours colours(bool dark) {
    const auto c = [](UINT32 rgb) { return D2D1::ColorF(rgb); };
    if (dark) return {c(0x15181C), c(0xECEFF2), c(0x9AA5B1), c(0x2B3138), c(0x5A9BD0), c(0xFF7F3E)};
    return {c(0xF6F8FA), c(0x15191E), c(0x5A6672), c(0xDCE2E8), c(0x3A7DB3), c(0xD9530A)};
}

/** 10 Gbit/s is 800 times 12 Mbit/s. In true proportion a keyboard would have no pipe at all. */
float thickness(int mbit) {
    if (mbit >= 20000) return 26;
    if (mbit >= 10000) return 21;
    if (mbit >= 5000) return 15;
    if (mbit >= 480) return 5;
    return mbit >= 12 ? 2.5f : 1.5f;
}

struct Row {
    const Device* device;
    const Finding* finding;
    int depth, parent;
    float y = 0;                   // middle of the pipe
};

void collect(const std::vector<Socket>& sockets, int depth, int parent, const std::vector<Finding>& findings, std::vector<Row>& rows) {
    for (const Socket& s : sockets) if (s.device) {
        const auto f = std::find_if(findings.begin(), findings.end(), [&](const Finding& x) { return x.device == s.device.get(); });
        rows.push_back({s.device.get(), f == findings.end() ? nullptr : &*f, depth, parent});
        collect(s.device->sockets, depth + 1, static_cast<int>(rows.size()) - 1, findings, rows);
    }
}

const wchar_t* place(Cause cause) {
    switch (cause) {
    case Cause::cable: return L"cable";
    case Cause::hub: case Cause::hubLink: return L"hub";
    case Cause::below10: return L"5 Gbit/s";
    default: return L"socket";
    }
}

}  // namespace

Picture::Picture(IDWriteFactory& write) : write_(write) {
    ComPtr<IDWriteFontCollection> fonts;
    UINT32 index = 0;
    BOOL modern = FALSE;
    write.GetSystemFontCollection(&fonts);
    if (fonts) fonts->FindFamilyName(L"Segoe UI Variable Text", &index, &modern);
    const auto make = [&](const wchar_t* family, float size, DWRITE_FONT_WEIGHT weight) {
        ComPtr<IDWriteTextFormat> f;
        write.CreateTextFormat(modern ? family : L"Segoe UI", nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"en-us", &f);
        return f;
    };
    title_ = make(L"Segoe UI Variable Display", 24, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    name_ = make(L"Segoe UI Variable Text", 14.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    body_ = make(L"Segoe UI Variable Text", 13, DWRITE_FONT_WEIGHT_NORMAL);
    small_ = make(L"Segoe UI Variable Small", 11.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
}

Picture::Text Picture::text(const std::wstring& s, IDWriteTextFormat* format, float width) const {
    Text t;
    write_.CreateTextLayout(s.c_str(), static_cast<UINT32>(s.size()), format, std::max(40.f, width), 10000, &t);
    return t;
}

float Picture::draw(ID2D1RenderTarget& target, const Computer& computer, const View& view) {
    const Colours c = colours(view.dark);
    ComPtr<ID2D1SolidColorBrush> brush;
    if (FAILED(target.CreateSolidColorBrush(c.ink, &brush))) return 0;
    const auto paint = [&](D2D1_COLOR_F colour, float alpha = 1) { colour.a = alpha; brush->SetColor(colour); return brush.Get(); };
    const auto put = [&](const Text& t, float x, float y, D2D1_COLOR_F colour) {
        DWRITE_TEXT_METRICS m{};
        t->GetMetrics(&m);
        target.DrawTextLayout({x, y}, t.Get(), paint(colour), D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
        return m.height;
    };
    target.Clear(c.back);
    target.SetTransform(D2D1::Matrix3x2F::Translation(0, -view.scroll));

    // The answer first.
    const auto findings = judge(computer);
    std::vector<Row> rows;
    for (const Controller& controller : computer) collect(controller.sockets, 0, -1, findings, rows);
    std::wstring answer = L"Everything runs as fast as it can";
    if (view.reading) answer = L"Looking at the sockets";
    else if (rows.empty()) answer = L"Nothing is plugged in";
    else if (findings.size() == 1) answer = findings[0].device->name + L" is held back";
    else if (!findings.empty()) answer = std::to_wstring(findings.size()) + L" devices are held back";
    const float margin = 24, width = view.size.width - 2 * margin;
    float y = 20;
    y += put(text(answer, title_.Get(), width), margin, y, c.ink) + 2;
    if (const int spare = freeUsb3(computer); spare >= 0 && !view.reading) {
        const std::wstring s = spare == 0 ? L"All USB 3 sockets of the computer are taken." : spare == 1 ? L"One USB 3 socket of the computer is free." : std::to_wstring(spare) + L" USB 3 sockets of the computer are free.";
        y += put(text(s, body_.Get(), width), margin, y, c.soft);
    }
    y += 22;

    // Text first, because it decides how far the pipes are apart.
    int deepest = 0;
    for (const Row& r : rows) deepest = std::max(deepest, r.depth);
    const float step = 34, column = margin + step * static_cast<float>(deepest) + 158;
    const auto trunk = [&](int depth) { return margin + 5 + step * static_cast<float>(depth); };
    for (Row& r : rows) {
        const Device& d = *r.device;
        r.y = y + 11;
        std::wstring name = d.name;
        for (const wchar_t letter : d.drives) name += std::wstring(L"  ") + letter + L":";
        const float room = view.size.width - margin - column;
        y += put(text(name, name_.Get(), room), column, y, c.ink) + 1;
        const Text speed = text(speedText(d.now) + (r.finding ? L" of " + speedText(d.able) : L""), body_.Get(), room);
        if (r.finding) {
            // The part it really gets stands out.
            paint(c.slow);
            ComPtr<ID2D1SolidColorBrush> slow;
            target.CreateSolidColorBrush(c.slow, &slow);
            speed->SetDrawingEffect(slow.Get(), {0, static_cast<UINT32>(speedText(d.now).size())});
        }
        y += put(speed, column, y, c.soft);
        if (r.finding) {
            y += 5;
            y += put(text(r.finding->why, body_.Get(), room), column, y, c.ink) + 3;
            y += put(text(r.finding->todo, body_.Get(), room), column, y, c.ink);
            if (!r.finding->cost.empty()) { y += 3; y += put(text(r.finding->cost, body_.Get(), room), column, y, c.soft); }
        }
        y += 20;
    }

    // Pipes. Behind a hub they start from its own one.
    const auto bar = [&](float x0, float y0, float x1, float y1, ID2D1Brush* b, float radius = 0) {
        target.FillRoundedRectangle(D2D1::RoundedRect({x0, y0, x1, y1}, radius, radius), b);
    };
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const Row* last = nullptr;
        for (const Row& r : rows) if (r.parent == static_cast<int>(i)) last = &r;
        if (!last) continue;
        const float x = trunk(rows[i].depth + 1), w = thickness(rows[i].device->now);
        bar(x - w / 2, rows[i].y, x + w / 2, last->y + thickness(last->device->now) / 2, paint(rows[i].finding ? c.slow : c.pipe), 1);
    }
    for (const Row& r : rows) {
        const float x0 = trunk(r.depth), x1 = column - 16, w = thickness(r.device->now) / 2, full = thickness(r.device->able) / 2;
        if (r.finding) {
            // What it could be: wide at the device, wide at a socket that is good enough, and narrow where the problem is.
            const bool cable = r.finding->cause == Cause::cable;
            const float bend = 26, left = cable ? x0 + 30 : x0, right = x1 - 34;
            ComPtr<ID2D1Factory> factory;
            target.GetFactory(&factory);
            const auto funnel = [&](float narrow, float wide, float end) {
                ComPtr<ID2D1PathGeometry> path;
                ComPtr<ID2D1GeometrySink> sink;
                if (FAILED(factory->CreatePathGeometry(&path)) || FAILED(path->Open(&sink))) return;
                const float half = (narrow + wide) / 2;
                sink->BeginFigure({narrow, r.y - w}, D2D1_FIGURE_BEGIN_FILLED);
                sink->AddBezier({{half, r.y - w}, {half, r.y - full}, {wide, r.y - full}});
                sink->AddLine({end, r.y - full});
                sink->AddLine({end, r.y + full});
                sink->AddLine({wide, r.y + full});
                sink->AddBezier({{half, r.y + full}, {half, r.y + w}, {narrow, r.y + w}});
                sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                sink->Close();
                target.FillGeometry(path.Get(), paint(c.slow, view.dark ? 0.34f : 0.26f));
            };
            funnel(right - bend, right, x1);
            const float start = r.parent < 0 ? x0 : x0 + thickness(rows[static_cast<std::size_t>(r.parent)].device->now) / 2;
            if (cable) funnel(left + bend - 8, left - 8, start);
            const Text label = text(place(r.finding->cause), small_.Get(), 100);
            DWRITE_TEXT_METRICS m{};
            label->GetMetrics(&m);
            const float middle = cable ? (left + right) / 2 : (x0 + 8 + right - bend) / 2;
            put(label, middle - m.width / 2, r.y - w - 3 - m.height, c.slow);
        }
        bar(x0, r.y - w, x1, r.y + w, paint(r.finding ? c.slow : c.pipe), std::min(w, 2.f));
    }
    // The computer itself.
    if (!rows.empty()) {
        const auto top = std::find_if(rows.rbegin(), rows.rend(), [](const Row& r) { return r.depth == 0; });
        bar(margin, rows.front().y - 16, margin + 10, top->y + 16, paint(c.ink), 3);
    }

    // The switch stays at the bottom of the window.
    target.SetTransform(D2D1::Matrix3x2F::Identity());
    const float line = view.size.height - FOOTER, middle = line + FOOTER / 2;
    target.FillRectangle({0, line, view.size.width, view.size.height}, paint(c.back));
    target.FillRectangle({0, line, view.size.width, line + 1}, paint(c.line));
    const D2D1_ROUNDED_RECT track = D2D1::RoundedRect({margin, middle - 9, margin + 34, middle + 9}, 9, 9);
    if (view.watching) target.FillRoundedRectangle(track, paint(c.pipe));
    else target.DrawRoundedRectangle(track, paint(c.soft), 1.5f);
    target.FillEllipse(D2D1::Ellipse({margin + (view.watching ? 25.f : 9.f), middle}, view.watching ? 6.f : 5.f, view.watching ? 6.f : 5.f), paint(view.watching ? c.back : c.soft));
    if (const float all = y, thumb = std::max(30.f, line * line / all); all > line) {
        const float top = view.scroll / (all - line) * (line - thumb);
        bar(view.size.width - 9, top + 3, view.size.width - 4, top + thumb - 3, paint(c.soft, 0.55f), 2.5f);
    }
    const Text label = text(L"Stay in the background and tell me when something is plugged in too slowly", body_.Get(), view.size.width - 2 * margin - 46);
    DWRITE_TEXT_METRICS m{};
    label->GetMetrics(&m);
    put(label, margin + 46, middle - m.height / 2, c.ink);
    return y + FOOTER;
}
