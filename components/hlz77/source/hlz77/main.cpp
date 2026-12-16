#include <zlib.h>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include "file_compressor.h"

int main(int argc, char* argv[]) {
    
    if (argc < 2 || strcmp(argv[1], "-h") == 0) {
        printf("only support compress_mode: 1/fixed, 2/default\n");
        printf("table_update_freq: 0~13\n");
        printf("Usage: <input_name> <output_name> <compress_mode> <table_update_freq>\n");
        exit(1);
    }
    if (argc < 5) {
        printf("Usage: <input_name> <output_name> <compress_mode> <table_update_freq>\n");
        exit(1);
    }

    std::string input_file = argv[1];
    std::string output_file = argv[2];
    int strategy;
    if (strcmp(argv[3], "1") == 0 || strcmp(argv[4], "fixed") == 0 || strcmp(argv[4], "FIXED") == 0) {
        strategy = Z_FIXED;
    }else if (strcmp(argv[3], "2") == 0 || strcmp(argv[4], "default") == 0 || strcmp(argv[4], "DEFAULT") == 0) {
        strategy = Z_DEFAULT_STRATEGY;
    }

    const int table_update_freq = atoi(argv[4]);
    if (table_update_freq < 0 || table_update_freq > 13) {
        printf("table_update_freq: 0~13\n");
        exit(1);
    }

    compress_file(input_file, output_file, strategy, table_update_freq);

}