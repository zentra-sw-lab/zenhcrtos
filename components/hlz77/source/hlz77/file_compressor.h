#ifndef COMPRESSOR_H
#define COMPRESSOR_H

#include <vector>
#include <string>

void compress_file(std::string& input_file, std::string& output_file, const int strategy, int update_freq);

std::pair<bool, std::vector<uint8_t>> verify_compression(const std::vector<uint8_t>& original_data, 
    const std::vector<uint8_t>& compressed_data);

#endif // COMPRESSOR_H
