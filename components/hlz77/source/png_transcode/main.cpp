#include <png.h>
#include <zlib.h>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include "png_compressor.h"

int main(int argc, char* argv[]) {
    
    if (argc < 2 || strcmp(argv[1], "-h") == 0) {
        printf("only support format: gray8, rgb888, gray_alpha88, rgba8888\n");
        printf("only support compress_mode: 1/fixed, 2/default\n");
        printf("table_update_freq: 0~13\n");

        printf("Usage: <png> <input_name> <output_name> <compress_mode> <table_update_freq>\n");
        printf("or\n");
        printf("Usage: <pixels> <input_name> <output_name> <compress_mode> <table_update_freq> <format> <width> <height>\n");
        exit(1);
    }
    std::string input_name = argv[2];
    std::string output_name = argv[3];
    int strategy;
    if (strcmp(argv[4], "1") == 0 || strcmp(argv[4], "fixed") == 0 || strcmp(argv[4], "FIXED") == 0) {
        strategy = Z_FIXED;
    }else if (strcmp(argv[4], "2") == 0 || strcmp(argv[4], "default") == 0 || strcmp(argv[4], "DEFAULT") == 0) {
        strategy = Z_DEFAULT_STRATEGY;
    }

    const int table_update_freq = atoi(argv[5]);
    if (table_update_freq < 0 || table_update_freq > 13) {
        printf("table_update_freq: 0~13\n");
        exit(1);
    }

    if ((strcmp(argv[1], "png") == 0 || strcmp(argv[1], "PNG") == 0) && argc == 6) {

        recompress_png(input_name, output_name, strategy, table_update_freq);
    }
    else if((strcmp(argv[1], "pixels") == 0 || strcmp(argv[1], "PIXELS") == 0) && argc == 9) {
        
        const int width = atoi(argv[7]);
        const int height = atoi(argv[8]);
        int size;
        int format;

        if (strcmp(argv[6], "gray8") == 0 || strcmp(argv[6], "GRAY8") == 0) {
            format = PNG_COLOR_TYPE_GRAY;
            size = width * height;
        }else if (strcmp(argv[6], "rgb888") == 0 || strcmp(argv[6], "RGB888") == 0) {
            format = PNG_COLOR_TYPE_RGB;
            size = width * height * 3;
        }else if (strcmp(argv[6], "gray_alpha88") == 0 || strcmp(argv[6], "GRAY_ALPHA88") == 0) {
            format = PNG_COLOR_TYPE_GRAY_ALPHA;
            size = width * height * 2;
        }else if (strcmp(argv[6],  "rgba8888") == 0 || strcmp(argv[6], "RGBA8888") == 0) {
            format = PNG_COLOR_TYPE_RGBA;
            size = width * height * 4;
        }else{
            printf("Unsupported input data format, or parameter mismatch.\n");
            exit(1);
        }

        uint8_t* pixels = (uint8_t*)malloc(size);
        FILE* fp = fopen(input_name.c_str(), "rb");
        if (!fp) {
            printf("Error: Cannot open file %s\n", input_name);
            exit(1);
        }else{
            fread(pixels, 1, size , fp);
            fclose(fp);
        }

        write_png(output_name, pixels, format, width, height, strategy, table_update_freq);
    }
    else{
        printf("Unsupported input data format, or parameter mismatch.\n");
    }

    return 0;
}
