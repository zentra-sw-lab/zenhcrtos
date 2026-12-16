## compress_tool

`compress_tool`通过重新链接修改过的zlib和libpng的动态库，实现文件的压缩、png图像的重压缩、纯像素数据的压缩。该压缩工具能自定义码表的更新频率，减少解码过程中构建码表的次数。

**项目结构**

```bash
.
|-- CMakeLists.txt
|-- README.md
|-- build
|-- include // 第三方库
|   |-- libpng.dll
|   |-- libpng1643
|   |-- libpng16d.dll
|   |-- libzlib.dll
|   |-- zlib-1.2.13
`-- src
    |-- file_encoder
    |   |-- CMakeLists.txt
    |   |-- file_compressor.cpp
    |   |-- file_compressor.h
    |   `-- main.cpp
    `-- png_encoder
        |-- CMakeLists.txt
        |-- main.cpp
        |-- png_compressor.cpp
        `-- png_compressor.h
```



### 项目构建

已通过CMakePresets.json配置了MinGW32、MinGW64环境的release和debug版本预设，需要在CMakePresets.json根据实际情况修改编译工具链路径变量`TOOLCHAIN_ROOT`。

然后在项目根目录下选择相应预设并构建即可，示例如下：
```bash
cmake --preset=release-x86_64
cmake --build --preset=release-x86_64
```
构建完毕后，可执行文件及依赖库存放于`build/x86_64/bin`目录下。

**注意**：需要保持compress_tool和zlib、libpng位于同级目录下，否则还需修改CMakePresets.json的`LIBPNG_PROJECT_DIR`和`ZLIB_PROJECT_DIR`为实际路径。

### png_encoder & file_encoder

#### 1. 压缩策略

- FIXED(fixed/1): 固定静态压缩
- DEFAULT(default/2): 静态压缩动态压缩中择优

#### 2. 码表更新频率

- table_update_freq: 0~13

  | table_update_freq |   0   |   1    |   2   |  3   |  4   |  5   |  6   |
  | ----------------- | :---: | :----: | :---: | :--: | :--: | :--: | :--: |
  | size              | 128KB | 1256KB | 512KB | 1MB  | 2MB  | 4MB  | 8MB  |

  | table_update_freq |  7   | 8    | 9    | 10    | 11    | 12   | 13    |
  | ----------------- | :--: | ---- | ---- | ----- | ----- | ---- | ----- |
  | size              | 16MB | 32MB | 64MB | 128MB | 256MB | 512M | 1024M |

#### 3. 支持的输入数据类型

- file_encoder
  - 任意文件
- png_encoder
  - pixels
    - RGB888
    - RGBA8888
    - GRAY8
    - GRAY_ALPHA88
  - .png 图像

#### 4. file_encoder示例

通过下述格式可以编码为png图像，也可以通过.exe -h来获取输入格式。

```bash
# Usage: .exe <input_name> <output_name> <compress_mode> <table_update_freq>
./file_encoder.exe hc_file.bin hc_file.flz default 12
```

#### 5. png_encoder示例

通过下述格式可以编码为png图像，也可以通过.exe -h来获取输入格式。

```bash
# Usage: exe <png> <input_name> <output_name> <compress_mode:> <table_update_freq>
# or
#Usage: exe <pixels> <input_name> <output_name> <compress_mode> <table_update_freq> <format> <width> <height>
./png_encoder png test.png recompress.png default 12
./png_encoder png test_pixels.bin output.png default 12 rgba8888 256 256
```
