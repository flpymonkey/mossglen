#pragma once

#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <stdarg.h>
#include <ctype.h>
#include <string>
#include <algorithm>

#ifndef INPUT_PULLUP
#define INPUT_PULLUP 0x05
#endif
#ifndef OUTPUT
#define OUTPUT 0x03
#endif
#ifndef HIGH
#define HIGH 1
#endif
#ifndef LOW
#define LOW 0
#endif

template <typename T, typename U, typename V>
inline auto constrain(T amt, U low, V high) -> decltype(amt) {
    return (amt < static_cast<T>(low)) ? static_cast<T>(low)
         : ((amt > static_cast<T>(high)) ? static_cast<T>(high) : amt);
}

using std::min;
using std::max;
using std::abs;

// Hardware callbacks implemented in emu_main.cpp / Emscripten JS
extern "C" {
    void em_serial_log(const char* msg);
    void em_play_tone(uint16_t freq, uint16_t durMs);
    uint32_t em_millis();
}

inline void pinMode(int, int) {}
inline void digitalWrite(int, int) {}
inline int digitalRead(int) { return HIGH; }
inline void delay(uint32_t) {}
inline unsigned long millis() { return static_cast<unsigned long>(em_millis()); }
inline void tone(int, uint16_t freq, uint16_t durMs) { em_play_tone(freq, durMs); }

class String {
public:
    std::string s;

    String() = default;
    String(const char* cstr) : s(cstr ? cstr : "") {}
    String(const std::string& str) : s(str) {}

    const char* c_str() const { return s.c_str(); }
    size_t length() const { return s.length(); }
    bool isEmpty() const { return s.empty(); }

    void trim() {
        size_t start = 0;
        while (start < s.size() && isspace(static_cast<unsigned char>(s[start]))) start++;
        size_t end = s.size();
        while (end > start && isspace(static_cast<unsigned char>(s[end - 1]))) end--;
        s = s.substr(start, end - start);
    }

    void toLowerCase() {
        for (char& c : s) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    }

    bool startsWith(const char* prefix) const {
        size_t len = strlen(prefix);
        return s.size() >= len && s.compare(0, len, prefix) == 0;
    }

    bool endsWith(const char* suffix) const {
        size_t len = strlen(suffix);
        return s.size() >= len && s.compare(s.size() - len, len, suffix) == 0;
    }

    String substring(size_t from) const {
        if (from >= s.size()) return String("");
        return String(s.substr(from));
    }

    String substring(size_t from, size_t to) const {
        if (from >= s.size() || to <= from) return String("");
        return String(s.substr(from, to - from));
    }

    int indexOf(char c, size_t from = 0) const {
        size_t pos = s.find(c, from);
        return (pos == std::string::npos) ? -1 : static_cast<int>(pos);
    }

    long toInt() const {
        return strtol(s.c_str(), nullptr, 10);
    }

    bool operator==(const char* rhs) const { return s == (rhs ? rhs : ""); }
    bool operator!=(const char* rhs) const { return !(*this == rhs); }
};

class SerialPort {
public:
    void begin(unsigned long) {}
    int available() { return 0; }
    String readStringUntil(char) { return String(""); }

    void print(const char* msg) {
        if (msg) em_serial_log(msg);
    }

    void println(const char* msg = "") {
        std::string line(msg ? msg : "");
        line.push_back('\n');
        em_serial_log(line.c_str());
    }

    void printf(const char* fmt, ...) {
        char buf[512];
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(buf, sizeof(buf), fmt, ap);
        va_end(ap);
        em_serial_log(buf);
    }
};

struct EspInfo {
    uint32_t getFlashChipSize() const { return 8u * 1024u * 1024u; }
    uint32_t getPsramSize() const { return 8u * 1024u * 1024u; }
};

extern SerialPort Serial;
extern EspInfo ESP;
