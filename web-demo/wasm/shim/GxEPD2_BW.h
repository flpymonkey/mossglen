#pragma once

#include <stdint.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "glcdfont.h"

constexpr uint16_t GxEPD_BLACK = 0;
constexpr uint16_t GxEPD_WHITE = 1;

extern "C" {
    void em_on_frame_ready(int isFullRefresh);
}

struct GxEPD2_420_GDEY042T81 {
    static constexpr int16_t WIDTH  = 400;
    static constexpr int16_t HEIGHT = 300;
    GxEPD2_420_GDEY042T81(int, int, int, int) {}
};

struct GxEPD2_420_SE0420NQ04 {
    static constexpr int16_t WIDTH  = 400;
    static constexpr int16_t HEIGHT = 300;
    GxEPD2_420_SE0420NQ04(int, int, int, int) {}
};

template <typename Driver, int16_t PageHeight>
class GxEPD2_BW {
public:
    static constexpr int16_t W = Driver::WIDTH;
    static constexpr int16_t H = Driver::HEIGHT;

    uint8_t fb[W * H]; // 0 = black, 1 = white
    int16_t cursorX = 0;
    int16_t cursorY = 0;
    uint16_t textColor = GxEPD_BLACK;
    uint8_t textSize = 1;
    bool fullRefreshPending = true;
    int pagePass = 0;

    explicit GxEPD2_BW(Driver) {
        memset(fb, 1, sizeof(fb));
    }

    void init(uint32_t, bool, uint16_t, bool) {
        memset(fb, 1, sizeof(fb));
    }

    void setRotation(uint8_t) {}

    void setFullWindow() {
        fullRefreshPending = true;
    }

    void setPartialWindow(int16_t, int16_t, int16_t, int16_t) {
        fullRefreshPending = false;
    }

    void firstPage() {
        pagePass = 0;
        memset(fb, 1, sizeof(fb));
    }

    bool nextPage() {
        em_on_frame_ready(fullRefreshPending ? 1 : 0);
        return false; // single-page full framebuffer in WASM
    }

    void powerOff() {}

    inline void drawPixel(int16_t x, int16_t y, uint16_t color) {
        if (x < 0 || x >= W || y < 0 || y >= H) return;
        fb[y * W + x] = (color == GxEPD_BLACK) ? 0 : 1;
    }

    void drawFastHLine(int16_t x, int16_t y, int16_t w, uint16_t color) {
        if (y < 0 || y >= H || w <= 0) return;
        int16_t x1 = x + w;
        if (x < 0) x = 0;
        if (x1 > W) x1 = W;
        uint8_t c = (color == GxEPD_BLACK) ? 0 : 1;
        for (int16_t px = x; px < x1; px++) fb[y * W + px] = c;
    }

    void drawFastVLine(int16_t x, int16_t y, int16_t h, uint16_t color) {
        if (x < 0 || x >= W || h <= 0) return;
        int16_t y1 = y + h;
        if (y < 0) y = 0;
        if (y1 > H) y1 = H;
        uint8_t c = (color == GxEPD_BLACK) ? 0 : 1;
        for (int16_t py = y; py < y1; py++) fb[py * W + x] = c;
    }

    void fillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color) {
        if (w <= 0 || h <= 0) return;
        for (int16_t py = y; py < y + h; py++) {
            drawFastHLine(x, py, w, color);
        }
    }

    void drawRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color) {
        drawFastHLine(x, y, w, color);
        drawFastHLine(x, y + h - 1, w, color);
        drawFastVLine(x, y, h, color);
        drawFastVLine(x + w - 1, y, h, color);
    }

    void drawLine(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint16_t color) {
        int16_t steep = abs(y1 - y0) > abs(x1 - x0);
        if (steep) {
            int16_t t = x0; x0 = y0; y0 = t;
            t = x1; x1 = y1; y1 = t;
        }
        if (x0 > x1) {
            int16_t t = x0; x0 = x1; x1 = t;
            t = y0; y0 = y1; y1 = t;
        }
        int16_t dx = x1 - x0;
        int16_t dy = abs(y1 - y0);
        int16_t err = dx / 2;
        int16_t ystep = (y0 < y1) ? 1 : -1;
        for (; x0 <= x1; x0++) {
            if (steep) drawPixel(y0, x0, color);
            else drawPixel(x0, y0, color);
            err -= dy;
            if (err < 0) {
                y0 += ystep;
                err += dx;
            }
        }
    }

    void drawCircle(int16_t x0, int16_t y0, int16_t r, uint16_t color) {
        int16_t f = 1 - r;
        int16_t ddF_x = 1;
        int16_t ddF_y = -2 * r;
        int16_t x = 0;
        int16_t y = r;
        drawPixel(x0, y0 + r, color);
        drawPixel(x0, y0 - r, color);
        drawPixel(x0 + r, y0, color);
        drawPixel(x0 - r, y0, color);
        while (x < y) {
            if (f >= 0) {
                y--;
                ddF_y += 2;
                f += ddF_y;
            }
            x++;
            ddF_x += 2;
            f += ddF_x;
            drawPixel(x0 + x, y0 + y, color);
            drawPixel(x0 - x, y0 + y, color);
            drawPixel(x0 + x, y0 - y, color);
            drawPixel(x0 - x, y0 - y, color);
            drawPixel(x0 + y, y0 + x, color);
            drawPixel(x0 - y, y0 + x, color);
            drawPixel(x0 + y, y0 - x, color);
            drawPixel(x0 - y, y0 - x, color);
        }
    }

    void drawCircleHelper(int16_t x0, int16_t y0, int16_t r, uint8_t cornername, uint16_t color) {
        int16_t f = 1 - r;
        int16_t ddF_x = 1;
        int16_t ddF_y = -2 * r;
        int16_t x = 0;
        int16_t y = r;
        while (x < y) {
            if (f >= 0) {
                y--;
                ddF_y += 2;
                f += ddF_y;
            }
            x++;
            ddF_x += 2;
            f += ddF_x;
            if (cornername & 0x4) {
                drawPixel(x0 + x, y0 + y, color);
                drawPixel(x0 + y, y0 + x, color);
            }
            if (cornername & 0x2) {
                drawPixel(x0 + x, y0 - y, color);
                drawPixel(x0 + y, y0 - x, color);
            }
            if (cornername & 0x8) {
                drawPixel(x0 - y, y0 + x, color);
                drawPixel(x0 - x, y0 + y, color);
            }
            if (cornername & 0x1) {
                drawPixel(x0 - y, y0 - x, color);
                drawPixel(x0 - x, y0 - y, color);
            }
        }
    }

    void fillCircleHelper(int16_t x0, int16_t y0, int16_t r, uint8_t corners, int16_t delta, uint16_t color) {
        int16_t f = 1 - r;
        int16_t ddF_x = 1;
        int16_t ddF_y = -2 * r;
        int16_t x = 0;
        int16_t y = r;
        int16_t px = x;
        int16_t py = y;
        delta++;
        while (x < y) {
            if (f >= 0) {
                y--;
                ddF_y += 2;
                f += ddF_y;
            }
            x++;
            ddF_x += 2;
            f += ddF_x;
            if (x < (y + 1)) {
                if (corners & 1) drawFastVLine(x0 + x, y0 - y, 2 * y + delta, color);
                if (corners & 2) drawFastVLine(x0 - x, y0 - y, 2 * y + delta, color);
            }
            if (y != py) {
                if (corners & 1) drawFastVLine(x0 + py, y0 - px, 2 * px + delta, color);
                if (corners & 2) drawFastVLine(x0 - py, y0 - px, 2 * px + delta, color);
                py = y;
            }
            px = x;
        }
    }

    void fillCircle(int16_t x0, int16_t y0, int16_t r, uint16_t color) {
        drawFastVLine(x0, y0 - r, 2 * r + 1, color);
        fillCircleHelper(x0, y0, r, 3, 0, color);
    }

    void drawRoundRect(int16_t x, int16_t y, int16_t w, int16_t h, int16_t r, uint16_t color) {
        int16_t maxR = ((w < h) ? w : h) / 2;
        if (r > maxR) r = maxR;
        drawFastHLine(x + r, y, w - 2 * r, color);
        drawFastHLine(x + r, y + h - 1, w - 2 * r, color);
        drawFastVLine(x, y + r, h - 2 * r, color);
        drawFastVLine(x + w - 1, y + r, h - 2 * r, color);
        drawCircleHelper(x + r, y + r, r, 1, color);
        drawCircleHelper(x + w - r - 1, y + r, r, 2, color);
        drawCircleHelper(x + w - r - 1, y + h - r - 1, r, 4, color);
        drawCircleHelper(x + r, y + h - r - 1, r, 8, color);
    }

    void fillRoundRect(int16_t x, int16_t y, int16_t w, int16_t h, int16_t r, uint16_t color) {
        int16_t maxR = ((w < h) ? w : h) / 2;
        if (r > maxR) r = maxR;
        fillRect(x + r, y, w - 2 * r, h, color);
        fillCircleHelper(x + w - r - 1, y + r, r, 1, h - 2 * r - 1, color);
        fillCircleHelper(x + r, y + r, r, 2, h - 2 * r - 1, color);
    }

    void drawTriangle(int16_t x0, int16_t y0, int16_t x1, int16_t y1, int16_t x2, int16_t y2, uint16_t color) {
        drawLine(x0, y0, x1, y1, color);
        drawLine(x1, y1, x2, y2, color);
        drawLine(x2, y2, x0, y0, color);
    }

    void fillTriangle(int16_t x0, int16_t y0, int16_t x1, int16_t y1, int16_t x2, int16_t y2, uint16_t color) {
        int16_t a, b, y, last;
        auto swap16 = [](int16_t& u, int16_t& v) { int16_t t = u; u = v; v = t; };
        if (y0 > y1) { swap16(y0, y1); swap16(x0, x1); }
        if (y1 > y2) { swap16(y2, y1); swap16(x2, x1); }
        if (y0 > y1) { swap16(y0, y1); swap16(x0, x1); }

        if (y0 == y2) {
            a = b = x0;
            if (x1 < a) a = x1; else if (x1 > b) b = x1;
            if (x2 < a) a = x2; else if (x2 > b) b = x2;
            drawFastHLine(a, y0, b - a + 1, color);
            return;
        }

        int16_t dx01 = x1 - x0, dy01 = y1 - y0;
        int16_t dx02 = x2 - x0, dy02 = y2 - y0;
        int16_t dx12 = x2 - x1, dy12 = y2 - y1;
        int32_t sa = 0, sb = 0;

        last = (y1 == y2) ? y1 : (y1 - 1);
        for (y = y0; y <= last; y++) {
            a = x0 + sa / dy01;
            b = x0 + sb / dy02;
            sa += dx01;
            sb += dx02;
            if (a > b) swap16(a, b);
            drawFastHLine(a, y, b - a + 1, color);
        }

        sa = static_cast<int32_t>(dx12) * (y - y1);
        sb = static_cast<int32_t>(dx02) * (y - y0);
        for (; y <= y2; y++) {
            a = x1 + sa / dy12;
            b = x0 + sb / dy02;
            sa += dx12;
            sb += dx02;
            if (a > b) swap16(a, b);
            drawFastHLine(a, y, b - a + 1, color);
        }
    }

    void drawBitmap(int16_t x, int16_t y, const uint8_t bitmap[], int16_t w, int16_t h, uint16_t color) {
        int16_t byteWidth = (w + 7) / 8;
        uint8_t b = 0;
        for (int16_t j = 0; j < h; j++, y++) {
            for (int16_t i = 0; i < w; i++) {
                if (i & 7) b <<= 1;
                else b = bitmap[j * byteWidth + i / 8];
                if (b & 0x80) drawPixel(x + i, y, color);
            }
        }
    }

    void setTextColor(uint16_t c) { textColor = c; }
    void setTextSize(uint8_t s) { textSize = (s > 0) ? s : 1; }
    void setCursor(int16_t x, int16_t y) { cursorX = x; cursorY = y; }

    void drawChar(int16_t x, int16_t y, unsigned char c, uint16_t color, uint8_t size) {
        if (c < 0x20 || c > 0x7E) c = '?';
        const uint8_t* glyph = GLCD_FONT_5X7[c - 0x20];
        for (int8_t col = 0; col < 5; col++) {
            uint8_t line = glyph[col];
            for (int8_t row = 0; row < 8; row++, line >>= 1) {
                if (line & 1) {
                    if (size == 1) drawPixel(x + col, y + row, color);
                    else fillRect(x + col * size, y + row * size, size, size, color);
                }
            }
        }
    }

    void writeChar(char c) {
        if (c == '\n') {
            cursorX = 0;
            cursorY += textSize * 8;
        } else if (c != '\r') {
            drawChar(cursorX, cursorY, static_cast<unsigned char>(c), textColor, textSize);
            cursorX += textSize * 6;
        }
    }

    void print(const char* str) {
        if (!str) return;
        while (*str) writeChar(*str++);
    }

    void printf(const char* fmt, ...) {
        char buf[256];
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(buf, sizeof(buf), fmt, ap);
        va_end(ap);
        print(buf);
    }
};
