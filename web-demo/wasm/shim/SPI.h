#pragma once

struct SpiBus {
    void begin(int, int, int, int) {}
};

extern SpiBus SPI;
