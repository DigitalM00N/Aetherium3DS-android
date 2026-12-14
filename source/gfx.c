#include "lang.h"
#include "gfx.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "elements.h"
#include "pxfont_glyphs.h"

// All text uses the pixel font: 1:1 at or below this size, doubled above it (titles, element
// names). The system font is only a fallback if the font sheet fails to load.
#define PX_MAX_SIZE 16.0f
#define PX_2X_MAX_SIZE 28.0f

#define TEXT_BUF_GLYPHS 4096
// The system font's glyphs are about 30 px tall at scale 1.0.
#define FONT_BASE_PX 30.0f

static C2D_SpriteSheet s_icons;
static C2D_SpriteSheet s_font;
static C2D_SpriteSheet s_art;
static C2D_SpriteSheet s_logo;
static C2D_SpriteSheet s_creatures;  // the Battlefield's (tools/make_creature_art.py)
static bool s_icon_outline_white;    // the icon atlas's outline pixels are white, not ink
#include "render.inc"
static bool icon_image(size_t index, C2D_Image* img)
{
    if (index < gfx_icon_count()) {
        *img = C2D_SpriteSheetGetImage(s_icons, index);
        return true;
    }
    if (s_woven_ok && element_is_woven((ElementId)index)) {
        img->tex = &s_woven;
        img->subtex = &s_woven_sub[woven_index((ElementId)index)];
        return true;
    }
    return false;
}

void gfx_icon(size_t index, float x, float y, float scale)
{
    C2D_Image img;
    if (!icon_image(index, &img))
        return;
    // Integer positions keep texels aligned to screen pixels.
    C2D_DrawImageAt(img, (int)x, (int)y, 0.5f, NULL, scale, scale);
}

void gfx_icon_centered(size_t index, float cx, float cy, float scale)
{
    float half = ICON_SIZE * scale / 2;
    gfx_icon(index, cx - half, cy - half, scale);
}

void gfx_icon_silhouette(size_t index, float cx, float cy, float scale, u32 color)
{
    C2D_Image img;
    if (!icon_image(index, &img))
        return;
    C2D_ImageTint tint;
    C2D_PlainImageTint(&tint, color, 1.0f);
    float half = ICON_SIZE * scale / 2;
    C2D_DrawImageAt(img, (int)(cx - half), (int)(cy - half), 0.5f, &tint, scale, scale);
}

// ---- pixel font -------------------------------------------------------------

static bool px_active(float size)
{
    (void)size;
    return s_font != NULL;
}

// Pixel scale for a text size: 1:1 up to PX_MAX_SIZE, doubled (2x2 screen pixels) up to
// PX_2X_MAX_SIZE, tripled above that (big symbols such as the "?" on a hidden element).
static int px_scale(float size)
{
    return size <= PX_MAX_SIZE ? 1 : size <= PX_2X_MAX_SIZE ? 2 : 3;
}

static int px_width_k(const char* s, const char* end, int k)
{
    const unsigned char* w = FONT_PX_W;
    int total = 0;
    while (s < end && *s) {
        int g = font_px_next(&s);
        total += w[g] + 1;
    }
    return total > 0 ? (total - 1) * k : 0;
}

// Top of the capitals: centred in the line box the caller laid out (y .. y + size).
static int px_top(float y, float size, int k)
{
    return (int)(y + size * 0.5f + 0.5f) - FONT_PX_ASCENT * k / 2;
}

// Draws at k times the font's size: each font pixel becomes k x k screen pixels.
static void px_draw_k(int x, int y, u32 color, const char* s, const char* end, int k)
{
    C2D_Image sheet = C2D_SpriteSheetGetImage(s_font, 0);
    float tw = sheet.tex->width, th = sheet.tex->height;
    const unsigned char* w = FONT_PX_W;
    C2D_ImageTint tint;
    C2D_PlainImageTint(&tint, color, 1.0f);
    while (s < end && *s) {
        int g = font_px_next(&s);
        if (g != 0) {
            float gx = (g % FONT_PX_COLS) * FONT_PX_CELL_W;
            float gy = (g / FONT_PX_COLS) * FONT_PX_CELL_H;  // the cell's top: headroom first
            Tex3DS_SubTexture st = {
                .width = w[g], .height = FONT_PX_ROWS,
                .left = gx / tw, .top = 1.0f - gy / th,
                .right = (gx + w[g]) / tw, .bottom = 1.0f - (gy + FONT_PX_ROWS) / th,
            };
            C2D_Image img = { sheet.tex, &st };
            C2D_DrawImageAt(img, x, y - FONT_PX_HEAD * k, 0.5f, &tint, (float)k, (float)k);
        }
        x += (w[g] + 1) * k;
    }
}

static int px_line_step(float size)
{
    return size < 11 ? 11 : (int)size;
}

static void px_text(float x, float y, float size, u32 color, int align, const char* str)
{
    int k = px_scale(size);
    int top = px_top(y, size, k);
    const char* line = str;
    while (*line) {
        const char* end = strchr(line, '\n');
        if (!end)
            end = line + strlen(line);
        int w = px_width_k(line, end, k);
        int lx = (int)x;
        if (align & C2D_AlignCenter)
            lx = (int)(x - w / 2);
        else if (align & C2D_AlignRight)
            lx = (int)(x - w);
        px_draw_k(lx, top, color, line, end, k);
        if (!*end)
            break;
        line = end + 1;
        top += px_line_step(size);
    }
}

static void px_text_wrap(float x, float y, float size, u32 color, float width, const char* str)
{
    int k = px_scale(size);
    int top = px_top(y, size, k);
    const char* p = str;
    while (*p) {
        // take words while they fit
        const char* line = p;
        const char* end = p;
        const char* q = p;
        while (*q && *q != '\n') {
            const char* word_end = q;
            while (*word_end && *word_end != ' ' && *word_end != '\n')
                word_end++;
            if (end != line && px_width_k(line, word_end, k) > width)
                break;
            end = word_end;
            q = word_end;
            while (*q == ' ')
                q++;
        }
        if (end == line)  // a single word longer than the width
            end = q;
        px_draw_k((int)x, top, color, line, end, k);
        top += px_line_step(size);
        p = end;
        while (*p == ' ')
            p++;
        if (*p == '\n')
            p++;
    }
}

// ---- text --------------------------------------------------------------------

void gfx_text(float x, float y, float size, u32 color, int align, const char* fmt, ...)
{
    char str[512];
    va_list args;
    va_start(args, fmt);
    vsnprintf(str, sizeof(str), tr(fmt), args);
    va_end(args);

    if (px_active(size)) {
        px_text(x, y, size, color, align, tr(str));
}
}

void gfx_text_wrap(float x, float y, float size, u32 color, float width, const char* str)
{
    if (px_active(size)) {
        px_text_wrap(x, y, size, color, width, tr(str));
        return;
    }
}

void gfx_rect(float x, float y, float w, float h, u32 color)
{
    C2D_DrawRectSolid(x, y, 0.5f, w, h, color);
}

void gfx_vgradient(float x, float y, float w, float h, u32 top, u32 bottom)
{
    C2D_DrawRectangle(x, y, 0.5f, w, h, top, top, bottom, bottom);
}

void gfx_art(int index, float x, float y)
{
    if (s_art && index >= 0 && (size_t)index < C2D_SpriteSheetCount(s_art))
        C2D_DrawImageAt(C2D_SpriteSheetGetImage(s_art, index), (int)x, (int)y, 0.5f, NULL, 1.0f, 1.0f);
}

void gfx_art_fade(int index, float x, float y, float alpha)
{
    if (alpha <= 0 || !s_art || index < 0 || (size_t)index >= C2D_SpriteSheetCount(s_art))
        return;
    C2D_ImageTint tint;
    C2D_AlphaImageTint(&tint, alpha > 1 ? 1 : alpha);
    C2D_DrawImageAt(C2D_SpriteSheetGetImage(s_art, index), (int)x, (int)y, 0.5f, &tint, 1.0f, 1.0f);
}

void gfx_creature(int index, float cx, float bottom, float sx, float sy, float alpha, u32 flash, float flash_amt)
{
    if (alpha <= 0 || !s_creatures || index < 0 || (size_t)index >= C2D_SpriteSheetCount(s_creatures))
        return;
    C2D_Image img = C2D_SpriteSheetGetImage(s_creatures, index);
    float w = img.subtex->width * sx, h = img.subtex->height * sy;
    if (alpha > 1)
        alpha = 1;
    if (flash_amt < 0)
        flash_amt = 0;
    if (flash_amt > 1)
        flash_amt = 1;
    C2D_ImageTint tint;
    u32 c = (flash & 0x00FFFFFF) | ((u32)(alpha * 255.0f + 0.5f) << 24);
    C2D_PlainImageTint(&tint, c, flash_amt);
    C2D_DrawImageAt(img, (int)(cx - w / 2), (int)(bottom - h), 0.5f, &tint, sx, sy);
}

void gfx_creature_size(int index, int* w, int* h)
{
    *w = *h = 0;
    if (!s_creatures || index < 0 || (size_t)index >= C2D_SpriteSheetCount(s_creatures))
        return;
    C2D_Image img = C2D_SpriteSheetGetImage(s_creatures, index);
    *w = img.subtex->width;
    *h = img.subtex->height;
}

// --- Rounded shapes -------------------------------------------------------------------
// Built from non-overlapping rows, so corners stay pixel-crisp and translucent colours
// never double up where pieces would overlap.

// How far row i (0 = the outermost row) of a corner of radius r is pushed in.
static int corner_inset(int r, int i)
{
    if (r <= 0 || i >= r)
        return 0;
    float dy = r - i - 0.5f;
    return (int)(r - sqrtf((float)(r * r) - dy * dy) + 0.5f);
}

void gfx_rrect(float fx, float fy, float fw, float fh, float fr, u32 color)
{
    int x = (int)floorf(fx), y = (int)floorf(fy), w = (int)fw, h = (int)fh, r = (int)fr;
    if (w <= 0 || h <= 0)
        return;
    if (r > w / 2) r = w / 2;
    if (r > h / 2) r = h / 2;
    for (int i = 0; i < r; i++) {
        int in = corner_inset(r, i);
        gfx_rect(x + in, y + i, w - 2 * in, 1, color);
        gfx_rect(x + in, y + h - 1 - i, w - 2 * in, 1, color);
    }
    gfx_rect(x, y + r, w, h - 2 * r, color);
}

void gfx_rrect_line(float fx, float fy, float fw, float fh, float fr, float ft, u32 color)
{
    int x = (int)floorf(fx), y = (int)floorf(fy), w = (int)fw, h = (int)fh, r = (int)fr, t = (int)ft;
    if (w <= 2 * t || h <= 2 * t) {
        gfx_rrect(fx, fy, fw, fh, fr, color);
        return;
    }
    if (r > w / 2) r = w / 2;
    if (r > h / 2) r = h / 2;
    int ri = r - t > 0 ? r - t : 0;  // inner radius
    int band = r > t + ri ? r : t + ri;  // rows that need per-row spans, top and bottom
    for (int i = 0; i < band; i++) {
        int o = corner_inset(r, i);
        for (int pass = 0; pass < 2; pass++) {
            int row = pass ? y + h - 1 - i : y + i;
            if (i < t) {
                gfx_rect(x + o, row, w - 2 * o, 1, color);
            } else {
                int in = t + corner_inset(ri, i - t);
                gfx_rect(x + o, row, in - o, 1, color);
                gfx_rect(x + w - in, row, in - o, 1, color);
            }
        }
    }
    gfx_rect(x, y + band, t, h - 2 * band, color);
    gfx_rect(x + w - t, y + band, t, h - 2 * band, color);
}

void gfx_circle(float cx, float cy, float r, u32 color)
{
    C2D_DrawCircleSolid(cx, cy, 0.5f, r, color);
}

void gfx_triangle(float x0, float y0, float x1, float y1, float x2, float y2, u32 color)
{
    C2D_DrawTriangle(x0, y0, color, x1, y1, color, x2, y2, color, 0.5f);
}

void gfx_art_part(int index, float sx, float sy, float w, float h, float x, float y)
{
    if (!s_art || index < 0 || (size_t)index >= C2D_SpriteSheetCount(s_art) || w <= 0 || h <= 0)
        return;
    C2D_Image img = C2D_SpriteSheetGetImage(s_art, index);
    const Tex3DS_SubTexture* st = img.subtex;
    float du = (st->right - st->left) / st->width, dv = (st->bottom - st->top) / st->height;
    Tex3DS_SubTexture part = {
        .width = (u16)w, .height = (u16)h,
        .left = st->left + du * sx, .top = st->top + dv * sy,
        .right = st->left + du * (sx + w), .bottom = st->top + dv * (sy + h),
    };
    C2D_Image piece = { img.tex, &part };
    C2D_DrawImageAt(piece, (int)x, (int)y, 0.5f, NULL, 1.0f, 1.0f);
}

float gfx_text_width(float size, const char* str)
{
    str=tr(str);
    if (px_active(size))
        return (float)px_width_k(str, str + strlen(str), px_scale(size));
return 0; }

float gfx_logo(int index, float cx, float y)
{
    if (!s_logo || index < 0 || (size_t)index >= C2D_SpriteSheetCount(s_logo))
        return 0;
    C2D_Image img = C2D_SpriteSheetGetImage(s_logo, index);
    C2D_DrawImageAt(img, (int)(cx - img.subtex->width / 2), (int)y, 0.5f, NULL, 1.0f, 1.0f);
    return img.subtex->height;
}

void gfx_icon_fade(size_t index, float cx, float cy, float scale, float alpha)
{
    C2D_Image img;
    if (alpha <= 0 || !icon_image(index, &img))
        return;
    C2D_ImageTint tint;
    C2D_AlphaImageTint(&tint, alpha > 1 ? 1 : alpha);
    float half = ICON_SIZE * scale / 2;
    C2D_DrawImageAt(img, (int)(cx - half), (int)(cy - half), 0.5f, &tint, scale, scale);
}
