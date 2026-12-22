#include "ui_theme.hpp"

#include <algorithm>
#include <iomanip>
#include <sstream>

namespace azp_ui {

std::wstring u8w(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring out(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

std::wstring fmt_d(double v, int prec) {
    std::wostringstream oss;
    oss << std::fixed << std::setprecision(prec) << v;
    return oss.str();
}

Gdiplus::Color zone_col(const std::string& z) {
    if (z == "A") return pal::ZoneA;
    if (z == "B") return pal::ZoneB;
    if (z == "C") return pal::ZoneC;
    return pal::ZoneD;
}

Gdiplus::Color zone_soft_col(const std::string& z) {
    if (z == "A") return pal::ZoneASoft;
    if (z == "B") return pal::ZoneBSoft;
    if (z == "C") return pal::ZoneCSoft;
    return pal::ZoneDSoft;
}

std::wstring zone_name_ru(const std::string& z) {
    if (z == "A") return L"НОРМА";
    if (z == "B") return L"ДОПУСТИМО";
    if (z == "C") return L"ТРЕВОГА";
    return L"АВАРИЯ";
}

void add_round_rect(Gdiplus::GraphicsPath& path, Gdiplus::REAL x, Gdiplus::REAL y,
                    Gdiplus::REAL w, Gdiplus::REAL h, Gdiplus::REAL r) {
    Gdiplus::REAL d = r * 2.0f;
    if (d > w) d = w;
    if (d > h) d = h;
    path.Reset();
    path.AddArc(x, y, d, d, 180.0f, 90.0f);
    path.AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
    path.AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
    path.AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

void fill_round_rect(Gdiplus::Graphics& g, Gdiplus::REAL x, Gdiplus::REAL y,
                     Gdiplus::REAL w, Gdiplus::REAL h, Gdiplus::REAL r,
                     const Gdiplus::Color& fill, const Gdiplus::Color* stroke,
                     Gdiplus::REAL stroke_w) {
    Gdiplus::GraphicsPath path;
    add_round_rect(path, x, y, w, h, r);
    Gdiplus::SolidBrush br(fill);
    g.FillPath(&br, &path);
    if (stroke) {
        Gdiplus::Pen pen(*stroke, stroke_w);
        g.DrawPath(&pen, &path);
    }
}

void fill_card(Gdiplus::Graphics& g, Gdiplus::REAL x, Gdiplus::REAL y,
               Gdiplus::REAL w, Gdiplus::REAL h, Gdiplus::REAL r, bool shadow) {
    if (shadow) {
        fill_round_rect(g, x, y + 3.0f, w, h, r, Gdiplus::Color(16, 15, 23, 42), nullptr);
        fill_round_rect(g, x, y + 1.0f, w, h, r, Gdiplus::Color(22, 15, 23, 42), nullptr);
    }
    fill_round_rect(g, x, y, w, h, r, pal::Surface, &pal::Border, 1.0f);
}

void draw_text(Gdiplus::Graphics& g, const std::wstring& s, const Gdiplus::Font& f,
               const Gdiplus::RectF& rc, const Gdiplus::Color& c,
               Gdiplus::StringAlignment halign, Gdiplus::StringAlignment valign, bool wrap) {
    Gdiplus::StringFormat sf;
    sf.SetAlignment(halign);
    sf.SetLineAlignment(valign);
    if (!wrap) {
        sf.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
        sf.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
    }
    Gdiplus::SolidBrush br(c);
    g.DrawString(s.c_str(), -1, &f, rc, &sf, &br);
}

void draw_pill(Gdiplus::Graphics& g, Gdiplus::REAL x, Gdiplus::REAL y,
               Gdiplus::REAL w, Gdiplus::REAL h, const std::wstring& text,
               const Gdiplus::Color& bg, const Gdiplus::Color& fg, float font_px) {
    fill_round_rect(g, x, y, w, h, h * 0.5f, bg, nullptr);
    Gdiplus::Font f(L"Segoe UI", font_px, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    draw_text(g, text, f, Gdiplus::RectF(x, y, w, h), fg,
              Gdiplus::StringAlignmentCenter, Gdiplus::StringAlignmentCenter, false);
}

void draw_progress_bar(Gdiplus::Graphics& g, Gdiplus::REAL x, Gdiplus::REAL y,
                       Gdiplus::REAL w, Gdiplus::REAL h, double frac,
                       const Gdiplus::Color& fill_col) {
    double cl = std::max(0.0, std::min(1.0, frac));
    fill_round_rect(g, x, y, w, h, h * 0.5f, Gdiplus::Color(226, 232, 240), nullptr);
    Gdiplus::REAL fw = static_cast<Gdiplus::REAL>(w * cl);
    if (fw > 2.0f) {
        fill_round_rect(g, x, y, fw, h, h * 0.5f, fill_col, nullptr);
    }
}

void draw_kpi_card(Gdiplus::Graphics& g, Gdiplus::REAL x, Gdiplus::REAL y,
                   Gdiplus::REAL w, Gdiplus::REAL h,
                   const std::wstring& label, const std::wstring& value,
                   const std::wstring& sub, const Gdiplus::Color& accent,
                   float scale) {
    fill_card(g, x, y, w, h, 10.0f * scale, true);
    // Left colored accent bar
    fill_round_rect(g, x, y + 10.0f * scale, 4.0f * scale, h - 20.0f * scale, 2.0f * scale, accent, nullptr);
    Gdiplus::Font fLbl(L"Segoe UI", 10.5f * scale, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font fVal(L"Segoe UI", 20.0f * scale, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font fSub(L"Segoe UI", 10.5f * scale, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    draw_text(g, label, fLbl, Gdiplus::RectF(x + 14.0f * scale, y + 8.0f * scale, w - 22.0f * scale, 18.0f * scale), pal::TextMuted);
    draw_text(g, value, fVal, Gdiplus::RectF(x + 14.0f * scale, y + 26.0f * scale, w - 22.0f * scale, 28.0f * scale), pal::Text);
    draw_text(g, sub, fSub, Gdiplus::RectF(x + 14.0f * scale, y + h - 22.0f * scale, w - 22.0f * scale, 16.0f * scale), pal::TextMuted);
}

} // namespace azp_ui
