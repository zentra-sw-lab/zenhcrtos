#include <iostream>
#include <fstream>
#include <string>
#include <stdlib.h>
#include <zlib.h>
#include <algorithm>
#include <vector>
#include <cstdint>

std::vector<uint8_t> read_file(std::string& file_path) {
    std::ifstream file(file_path.c_str(), std::ios::binary);
    if (!file.is_open()) throw std::runtime_error("Failed to open file");

    file.seekg(0, std::ios::end);
    size_t file_size = file.tellg();
    file.seekg(0, std::ios::beg);
    

    std::vector<uint8_t> data(file_size);
    if (!file.read(reinterpret_cast<char*>(data.data()), file_size)) {
        throw std::runtime_error("failed to read file: " + file_path);
    }
    return data;
}

std::vector<uint8_t> compress_data(const std::vector<uint8_t>& original_data, const int strategy, const int update_freq) {
    z_stream strm;
    strm.zalloc = Z_NULL;
    strm.zfree = Z_NULL;
    strm.opaque = Z_NULL;

    // 设置压缩参数
    int level = Z_BEST_COMPRESSION;

    // 初始化压缩流
    if (deflateInit2_hichip(&strm, level, Z_DEFLATED,
        MAX_WBITS, 9,  
        strategy, update_freq) != Z_OK) {
        throw std::runtime_error("deflateInit2_hichip failed");
    }

    // 计算最大输出大小
    uLong bound = deflateBound(&strm, original_data.size());
    std::vector<uint8_t> compressed_data(bound);

    // 设置输入输出
    strm.next_in = const_cast<Bytef*>(original_data.data());
    strm.avail_in = original_data.size();
    strm.next_out = compressed_data.data();
    strm.avail_out = compressed_data.size();

    // 执行压缩
    int ret = deflate(&strm, Z_FINISH);
    if (ret != Z_STREAM_END) {
        deflateEnd(&strm);
        throw std::runtime_error("deflate failed");
    }

    // 调整输出大小
    compressed_data.resize(strm.total_out);
    deflateEnd(&strm);
    return compressed_data;
}

// 验证压缩数据
std::pair<bool, std::vector<uint8_t>> verify_compression(const std::vector<uint8_t>& original_data,
                                                       const std::vector<uint8_t>& compressed_data) {
    std::vector<uint8_t> decompressed_data(original_data.size() * 2); // 预估大小
    uLongf decompressed_size = decompressed_data.size();

    int ret = uncompress(decompressed_data.data(), &decompressed_size,
                            compressed_data.data(), compressed_data.size());

    if (ret != Z_OK) {
        return {false, {}};
    }

    decompressed_data.resize(original_data.size());
    bool is_valid = (decompressed_data == original_data);
    return {is_valid, compressed_data};
}

void compress_file(std::string& input_file, std::string& output_file, const int strategy, int update_freq) {
    // 读取并压缩文件
    auto original_data = read_file(input_file);
    auto compressed_data = compress_data(original_data, strategy, update_freq);

    // 验证压缩
    auto verificationResult = verify_compression(original_data, compressed_data);
    if (!verificationResult.first) {
        throw std::runtime_error("faild to verify compressed data");
    }

    // 保存压缩文件
    FILE* fp_out = fopen(output_file.c_str(), "wb");
    if (!fp_out) {
        std::cerr << "Error: Cannot open output file" << std::endl;
    }
    fwrite(compressed_data.data(), 1, compressed_data.size(), fp_out);
}
