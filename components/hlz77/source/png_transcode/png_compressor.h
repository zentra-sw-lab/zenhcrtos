#include <iostream>
#include <fstream>
#include <vector>
#include <string>
#include <png.h>
#include <zlib.h>
#include <cstdint>

constexpr uint8_t PNG_HEADER[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};

struct IHDR {
    uint32_t width;
    uint32_t height;
    uint8_t bit_depth;
    uint8_t color_type;
    uint8_t compression;
    uint8_t filter;
    uint8_t interlace;
};

struct Chunk{
    std::string chunk_type;
    uint32_t chunk_len;
    std::vector<uint8_t> chunk_data;
    uint32_t crc;
};

enum PngFilterType {
    FILTER_NONE    = 0,
    FILTER_SUB     = 1,
    FILTER_UP      = 2,
    FILTER_AVERAGE = 3,
    FILTER_PAETH   = 4
};

void recompress_png(std::string& input_file, std::string& output_file, const int strategy, const int update_freq);

void write_png(std::string& filename, uint8_t* pixels, int format, int width, int height, int strategy, int table_update_freq);
