#include "png_compressor.h"
#include <stdlib.h>
#include <cstring>


void write_png(std::string& filename, uint8_t* pixels, int format, int width, int height, int strategy, int table_update_freq) {
    FILE* fp = fopen(filename.c_str(), "wb");
    const int bit_depth = 8;
    if (!fp) {
        fprintf(stderr, "Error: Cannot open file %s\n", filename.c_str());
        return;
    }

    // 初始化 libpng
    png_structp png_ptr = png_create_write_struct(
        PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    if (!png_ptr) {
        fclose(fp);
        fprintf(stderr, "Error: png_create_write_struct failed\n");
        return;
    }

    png_infop info_ptr = png_create_info_struct(png_ptr);
    if (!info_ptr) {
        png_destroy_write_struct(&png_ptr, NULL);
        fclose(fp);
        fprintf(stderr, "Error: png_create_info_struct failed\n");
        return;
    }

    // 错误处理设置
    if (setjmp(png_jmpbuf(png_ptr))) {
        png_destroy_write_struct(&png_ptr, &info_ptr);
        fclose(fp);
        fprintf(stderr, "Error during PNG creation\n");
        return;
    }

    png_init_io(png_ptr, fp);

    png_set_IHDR(
        png_ptr, info_ptr,
        width, height,
        bit_depth,
        format,
        PNG_INTERLACE_NONE,
        PNG_COMPRESSION_TYPE_DEFAULT,
        PNG_FILTER_TYPE_DEFAULT
    );
    png_set_compression_strategy(png_ptr, strategy);
    png_set_compression_level(png_ptr, Z_BEST_COMPRESSION);
    png_set_compression_expand_buf_log2(png_ptr, table_update_freq);

    png_write_info(png_ptr, info_ptr);

    int bytes_per_pixel;
    if (format == PNG_COLOR_TYPE_GRAY) {
        bytes_per_pixel = 1;
    }else if (format == PNG_COLOR_TYPE_RGB) {
        bytes_per_pixel = 3;
    }else if (format == PNG_COLOR_TYPE_GRAY_ALPHA) {
        bytes_per_pixel = 2;
    }else if (format == PNG_COLOR_TYPE_RGBA) {
        bytes_per_pixel = 4;
    }

    png_bytep row_pointers[height];
    for (int y = 0; y < height; y++) {
        row_pointers[y] = &pixels[y * width * bytes_per_pixel]; 
    }

    // 关键步骤：写入图像数据
    png_write_image(png_ptr, row_pointers);
    png_write_end(png_ptr, NULL);

    // 清理资源
    png_destroy_write_struct(&png_ptr, &info_ptr);
    fclose(fp);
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

void parse(const std::vector<uint8_t>& data, IHDR& ihdr)
{
    if (data.size() < 13) {
        throw std::runtime_error("Invalid IHDR data size");
    }

    ihdr.width = (data[0] << 24) | (data[1] << 16) | (data[2] << 8) | data[3];
    ihdr.height = (data[4] << 24) | (data[5] << 16) | (data[6] << 8) | data[7];
    ihdr.bit_depth = data[8];
    ihdr.color_type = data[9];
    ihdr.compression = data[10];
    ihdr.filter = data[11];
    ihdr.interlace = data[12];

    if (ihdr.compression != 0) throw std::runtime_error("Unsupported compression method");
    if (ihdr.filter != 0) throw std::runtime_error("Unsupported filter method");
    if (ihdr.interlace >= 1) throw std::runtime_error("Unsupported interlace method");
}

void  read_idat(const std::string& filename, IHDR& ihdr, std::vector<Chunk>& chunks, std::vector<std::vector<uint8_t>> &compressed_data) {
    std::ifstream file(filename, std::ios::binary);
    if (!file.is_open()) throw std::runtime_error("Failed to open file");

    uint8_t header[8];
    file.read(reinterpret_cast<char*>(header), sizeof(header));
    if (std::memcmp(header, PNG_HEADER, sizeof(header)) != 0) exit(1);

    chunks.clear();
    compressed_data.clear();

    int chunk_i = 0;
    while (true) {
        uint8_t len_buf[4];
        file.read(reinterpret_cast<char*>(len_buf), sizeof(len_buf));
        if (file.gcount() != sizeof(len_buf)) break;
        chunks.resize(chunk_i + 1);

        const uint32_t chunk_len =
                (static_cast<uint32_t>(len_buf[0]) << 24) |
                (static_cast<uint32_t>(len_buf[1]) << 16) |
                (static_cast<uint32_t>(len_buf[2]) << 8) |
                static_cast<uint32_t>(len_buf[3]);
        chunks[chunk_i].chunk_len = chunk_len;

        char type_buf[4];
        file.read(type_buf, sizeof(type_buf));
        if (file.gcount() != sizeof(type_buf)) break;
        const std::string chunk_type(type_buf, 4);
        chunks[chunk_i].chunk_type = chunk_type;

        std::vector<uint8_t> chunk_data(chunk_len);
        if (chunk_len> 0) {
            file.read(reinterpret_cast<char*>(chunk_data.data()), chunk_len);
            if (file.gcount() != static_cast<std::streamsize>(chunk_len)) {
                throw std::runtime_error("Failed to read chunk data");
            }
        }

        chunks[chunk_i].chunk_data = chunk_data;

        uint8_t crc_buf[4];
        file.read(reinterpret_cast<char*>(crc_buf), sizeof(crc_buf));
        const uint32_t crc =
            (static_cast<uint32_t>(crc_buf[0]) << 24) |
            (static_cast<uint32_t>(crc_buf[1]) << 16) |
            (static_cast<uint32_t>(crc_buf[2]) << 8) |
            static_cast<uint32_t>(crc_buf[3]);
        chunks[chunk_i].crc = crc;

        if (chunk_type == "IHDR") {
            if (chunk_len != 13) throw std::runtime_error("Invalid IHDR length");
            parse(chunk_data, ihdr);
        }else if (chunk_type == "IDAT") {
            compressed_data.emplace_back(chunk_data);
        } else if (chunk_type == "IEND") {
            break;
        }
        chunk_i++;
    }
}

void inflate_png_data(std::vector<uint8_t>& inflated_data, IHDR& ihdr, std::vector<std::vector<uint8_t>>& idat_data){
    std::vector<uint8_t> bitstream;
    const size_t row_bytes = ((ihdr.width * 
        (ihdr.color_type == 0 ? 1 :
        ihdr.color_type == 2 ? 3 :
        ihdr.color_type == 3 ? 1 :
        ihdr.color_type == 4 ? 2 : 4) * 
        ihdr.bit_depth + 7)/ 8  + 1);
    const size_t estimated_size = row_bytes * ihdr.height;
    inflated_data.resize(estimated_size * 2); // 2倍缓冲
    
    int i = 0;
    
    bitstream = idat_data[i];
    i++;

    z_stream strm;
    strm.zalloc = Z_NULL;
    strm.zfree = Z_NULL;
    strm.opaque = Z_NULL;
    
    // 初始化 inflate
    if (inflateInit(&strm) != Z_OK) {
        throw std::runtime_error("Failed to initialize inflate");
    }
    strm.next_in = const_cast<Bytef*>(bitstream.data());
    strm.avail_in = bitstream.size();

    // 3. 执行解压
    strm.next_out = inflated_data.data();
    strm.avail_out = inflated_data.size();
    int ret;
    while ((ret = inflate(&strm, Z_SYNC_FLUSH)) == Z_OK) {
        if (strm.avail_out == 0) {
            // 扩大缓冲区
            const size_t old_size = inflated_data.size();
            inflated_data.resize(old_size * 2);
            strm.next_out = inflated_data.data() + old_size;
            strm.avail_out = old_size;
        }
        if (strm.avail_in == 0) {
            if (idat_data.size() > i) {
                bitstream = idat_data[i];
                i++;
                strm.next_in = const_cast<Bytef*>(bitstream.data());
                strm.avail_in = bitstream.size();
            } else {
                break;
            }
        }
    }
    if (ret != Z_STREAM_END) {
        throw std::runtime_error("Inflate failed: " + std::string(strm.msg));
    }
    inflated_data.resize(strm.total_out);
}

void deflate_png_data(std::vector<uint8_t>& defalte_data, std::vector<uint8_t>& inflated_data,
    const int strategy, const int update_freq){

    defalte_data = compress_data(inflated_data, strategy, update_freq);
}

void write_chunks(FILE* fp_out, std::vector<Chunk>& chunks){
    fwrite(PNG_HEADER, 8, 1, fp_out);
    uint32_t chunk_len_temp = 0;
    uint32_t chunk_crc_temp = 0;
    for(int i=0; i<chunks.size(); i++){
        chunk_len_temp = ((chunks[i].chunk_len & 0xff) << 24) |
                        ((chunks[i].chunk_len & 0xff00) << 8) |
                        ((chunks[i].chunk_len & 0xff0000) >> 8) |
                        ((chunks[i].chunk_len & 0xff000000) >> 24);
        fwrite(&chunk_len_temp, 4, 1, fp_out);
        fwrite(chunks[i].chunk_type.c_str(), 4, 1, fp_out);
        fwrite(chunks[i].chunk_data.data(), chunks[i].chunk_len, 1, fp_out);
        chunk_crc_temp = ((chunks[i].crc & 0xff) << 24) |
                        ((chunks[i].crc & 0xff00) << 8) |
                        ((chunks[i].crc & 0xff0000) >> 8) |
                        ((chunks[i].crc & 0xff000000) >> 24);
        fwrite(&chunk_crc_temp, 4, 1, fp_out);
    }
}

uint32_t getAdler32(const std::vector<uint8_t> data){
    if (data.size() < 4) {
        throw std::runtime_error("Invalid data size");
    }
    return (data[data.size() - 4] << 24) | (data[data.size() - 3] << 16) | (data[data.size() - 2] << 8) | data[data.size() - 1];
}

void recompress_png(std::string& input_file, std::string& output_file, const int strategy, const int update_freq){
    std::vector<std::vector<uint8_t>> idat_data;
    IHDR ihdr;
    std::vector<Chunk> chunks;
    // 获取idat和其他chunks
    read_idat(input_file, ihdr, chunks, idat_data);

    //解压idat数据
    std::vector<uint8_t> uncompress_data;
    inflate_png_data(uncompress_data, ihdr, idat_data);

    std::vector<uint8_t> compress_data;
    deflate_png_data(compress_data, uncompress_data, strategy, update_freq);
    
    uint32_t adler32_data = getAdler32(idat_data[idat_data.size()-1]);

    bool has_idat = false;
    uint8_t idat_chunk_id;
    for(int i=0; i<chunks.size(); i++){
        if(chunks[i].chunk_type == "IDAT" && has_idat == false){

            compress_data.push_back((adler32_data & 0xff000000) >> 24);
            compress_data.push_back((adler32_data & 0xff0000) >> 16);
            compress_data.push_back((adler32_data & 0xff00) >> 8);
            compress_data.push_back(adler32_data & 0xff);

            chunks[i].chunk_len = compress_data.size(); 
            chunks[i].chunk_data = compress_data;

            idat_chunk_id = i;
            has_idat = true;
        }else if(chunks[i].chunk_type == "IDAT" && has_idat == true){
            chunks.erase(chunks.begin() + i);
            i--;
        }
    }
    uint32_t crc = crc32(0L, Z_NULL, 0);
    std::vector<uint8_t> crc_data = {'I', 'D', 'A', 'T'};
    crc_data.insert(crc_data.end(), compress_data.begin(), compress_data.end());
    crc = crc32(crc, crc_data.data(), crc_data.size());
    chunks[idat_chunk_id].crc = crc;

    FILE* fp_out = fopen(output_file.c_str(), "wb");
    if (!fp_out) {
        std::cerr << "Error: Cannot open output file" << std::endl;
    }
    write_chunks(fp_out, chunks);
    fclose(fp_out);
}
