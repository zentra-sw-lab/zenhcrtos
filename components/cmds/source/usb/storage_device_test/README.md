# 存储设备测试用例 (Storage Device Test)

本模块提供一组控制台命令，用于对挂载在 `/media` 下的 U 盘、SD/TF 卡等存储设备进行读写速度、数据正确性及特定 U 盘问题的测试。

---

## 前置条件

- 设备上已插入 U 盘或 SD/TF 卡，并挂载在 `/media` 下（例如 `/media/sda1`）。
- 运行前请确保 `/media` 下存在至少一个子目录（即至少一块存储设备），否则命令会报错并提示：`Error: please plugin U-disk or SD/TF card`。

---

## 通用选项说明

| 选项 | 含义 | 说明 |
|------|------|------|
| `-h` | 帮助 | 打印该命令的用法说明并退出。 |
| `-i 0` | I/O 接口 | **POSIX I/O**（`open/read/write/lseek`），默认。 |
| `-i 1` | I/O 接口 | **C 库 I/O**（`fopen/fread/fwrite/fseek`）。 |
| `-a 0` | 缓冲区对齐 | 非对齐缓冲区（默认，除注明外）。 |
| `-a 1` | 缓冲区对齐 | 32KB 对齐缓冲区，用于验证 DMA/对齐相关行为。 |

**容量格式**（`-s` 或 `-t` 等接受大小的参数）：支持纯数字（字节）、带 `K`/`k`（千字节）、带 `M`/`m`（兆字节），例如：`1024`、`64K`、`10M`。

---

## 测试命令一览

| 命令 | 功能简述 |
|------|-----------|
| `speed` | 综合读写速度测试（写后读，测速）。 |
| `read_speed` | 纯读速度测试（可先写再读，可选校验）。 |
| `write_speed` | 纯写速度测试（可写后校验）。 |
| `data_verify` | 数据正确性测试（写确定模式再读回逐字节校验）。 |
| `random_read` | 随机/固定偏移读测试（用于复现偏移相关 bug）。 |
| `udisk_bug_test` | U 盘特定 bug 测试（指定 seek 位置读至 EOF，可导出并校验）。 |

---

## 1. speed — 综合速度测试

对 `/media` 下每块设备执行：创建临时文件 → 写 → 读，并统计读写速度。  
测试文件名为 `hichip-test-<magic>.bin`，默认单次测试数据量为 2MB，可通过 `-t` 控制轮数（支持无限循环）。

**用法：**
```text
speed [-h] [-t count] [-s size] [-i 0|1] [-a 0|1]
```

| 选项 | 说明 | 默认 |
|------|------|------|
| `-t count` | 测试轮数；`-1` 表示无限循环 | -1（无限） |
| `-s size` | 每轮测试数据量（字节/K/M） | 2M |

**示例：**
```text
speed
speed -t 3 -s 10M
speed -i 1 -a 1
```

---

## 2. read_speed — 读速度测试

对 `/media` 下每块设备执行读速度测试。会先在设备上生成测试文件（`hichip-read-test-<magic>.bin`），再多次读取并测速；可选 `-r` 做读后数据校验。

**用法：**
```text
read_speed [-h] [-t count] [-s size] [-r] [-i 0|1] [-a 0|1]
```

| 选项 | 说明 | 默认 |
|------|------|------|
| `-t count` | 每设备测试次数（核心逻辑中可表示轮数/无限等） | -1 |
| `-s size` | 测试文件大小（字节/K/M） | 10M |
| `-r` | 读后进行数据校验 | 关闭 |

**示例：**
```text
read_speed
read_speed -t 5 -s 20M -r
read_speed -i 0 -a 1
```

---

## 3. write_speed — 写速度测试

对 `/media` 下每块设备执行写速度测试。在设备上创建临时文件并写入数据；可选 `-r` 写后读回校验。

**用法：**
```text
write_speed [-h] [-t count] [-s size] [-r] [-i 0|1] [-a 0|1]
```

| 选项 | 说明 | 默认 |
|------|------|------|
| `-t count` | 每设备写测试轮数 | 10 |
| `-s size` | 每轮写入数据量（字节/K/M） | 2M |
| `-r` | 写完后读回并校验 | 关闭 |

**示例：**
```text
write_speed
write_speed -t 3 -s 5M -r
```

---

## 4. data_verify — 数据正确性测试

对 `/media` 下每块设备做写+读+逐字节校验。写入内容为确定模式：`byte[i] = i & 0xFF`，读回后与预期比较；失败时会输出首错位置、错误率及按 32KB 块的错误分布，并可将读回数据保存为 `*-read*` 文件便于在 PC 上对比。

**用法：**
```text
data_verify [-h] [-t count] [-s size]
```

| 选项 | 说明 | 默认 |
|------|------|------|
| `-t count` | 测试轮数（每轮遍历所有设备） | 1 |
| `-s size` | 单次校验数据量（字节/K/M） | 2M |

**示例：**
```text
data_verify
data_verify -t 3 -s 50M
```

---

## 5. random_read — 随机/固定偏移读测试

从**指定文件**中在随机或固定偏移处进行 32KB 读，并校验内容是否满足 `byte[i] = (offset+i) & 0xFF`（即文件需为由该规则生成的参考数据）。用于复现与偏移、对齐、POSIX vs C 库相关的 U 盘读问题。

可将本目录下的参考文件 `data_verify_reference_50MB.bin` 拷贝到待测存储设备根目录（如 `/media/sda1/`），然后通过 `-F` 指定该文件进行测试，例如：`random_read -F /media/sda1/data_verify_reference_50MB.bin`。

**用法：**
```text
random_read -F <file_path> [-h] [-t count] [-i 0|1] [-a 0|1] [-s offset] [-v]
```

| 选项 | 说明 | 默认 |
|------|------|------|
| `-F file_path` | 输入文件路径（**必选**） | - |
| `-t count` | 读测试次数 | 10 |
| `-s offset` | 固定偏移（字节）；不指定则随机偏移 | 随机 |
| `-v` | 只读不校验 | 校验 |

**示例：**
```text
random_read -F /media/sda1/test.bin
random_read -F /media/sda1/test.bin -s 1081344 -i 0 -a 1
random_read -F /media/sda1/test.bin -s 1081388 -i 0 -a 1
random_read -F /media/sda1/test.bin -s 1081388 -i 1 -a 0 -v
```

---

## 6. udisk_bug_test — U 盘 Bug 测试

从**指定文件**的某一位置（默认 1081388）开始读至文件末尾，并逐块校验内容是否为 `byte[i] = (offset+i) & 0xFF`。可选将读出的数据写入另一文件（`-O`），便于在 PC 上对比或复现问题。

可将本目录下的参考文件 `data_verify_reference_50MB.bin` 拷贝到待测存储设备根目录（如 `/media/sda1/`），然后通过 `-F` 指定该文件进行测试，例如：`udisk_bug_test -F /media/sda1/data_verify_reference_50MB.bin`。

**用法：**
```text
udisk_bug_test -F <file_path> [-h] [-O output_file] [-i 0|1] [-s seek_pos] [-a 0|1] [-v]
```

| 选项 | 说明 | 默认 |
|------|------|------|
| `-F file_path` | 输入文件路径（**必选**） | - |
| `-O output_file` | 将读出的数据写入该文件 | 不写文件 |
| `-s seek_pos` | 起始 seek 位置（字节） | 1081388 |
| `-v` | 只读不校验（仅测读速/行为） | 校验 |

**示例：**
```text
udisk_bug_test -F /media/sda1/ref.bin
udisk_bug_test -F /media/sda1/ref.bin -O /tmp/out.bin -s 1081388
udisk_bug_test -F /media/sda1/ref.bin -i 0 -a 0 -v
```

---

## 参考数据文件

- `random_read` 与 `udisk_bug_test` 期望文件内容满足：**byte[i] = (i & 0xFF)**（从偏移 0 起依次 0,1,2,...）。
- 目录下提供的 `data_verify_reference_50MB.bin` 为 50MB 参考数据：既可用来与 `data_verify` 生成的读回文件在 PC 上对比，也可拷贝到待测存储设备根目录后，用 `random_read -F <路径>` 和 `udisk_bug_test -F <路径>` 指定该文件进行测试。

---

## 常见用法小结

- **快速测速**：`speed` 或 `read_speed` / `write_speed`。
- **验证写入是否正确**：`data_verify -t 2 -s 10M` 或 `write_speed -r`。
- **复现偏移/对齐相关读异常**：使用 `random_read -F <file> -s <offset> -i 0|1 -a 0|1` 组合 POSIX/C 库与对齐/非对齐缓冲区。
- **复现特定 seek 读问题**：`udisk_bug_test -F <file> [-O out.bin] [-s 1081388]`。

所有命令均支持 `-h` 查看当前实现的用法与默认值。

---

## 代码审查摘要（Test Case Review）

针对 `test_cases.c` 中上述 6 个测试入口的审查结论如下。

### 优点

- **接口统一**：均支持 `-h`，参数解析风格一致（手写 `strcmp` 解析），错误提示清晰。
- **可配置性**：`-i`（POSIX/C 库）、`-a`（对齐/非对齐）、`-t`/`-s` 等覆盖常见测试场景。
- **并发与封装**：实际测试在 `run_test_in_thread` 中执行，便于隔离和复现问题。
- **数据校验完善**：`data_verify` 在失败时输出首错位置、错误率、32KB 块统计并可保存读回数据；`random_read`/`udisk_bug_test` 的校验逻辑与预期模式一致（`byte[i] = (offset+i) & 0xFF`）。
- **资源管理**：多数路径下 `fclose`/`close`/`free`/`aligned_free` 成对出现，清理逻辑清晰。

### 建议与潜在问题

1. **random_read 的 cleanup 与内存**（已修复）  
   - `random_offset_read_test` 的 cleanup 已修正：`use_clib` 分支下按 `use_aligned_buf` 分别调用 `aligned_free(read_buf)` 或 `free(raw_buf)`，不再误用 `free(read_buf)` 或泄漏 `raw_buf`。

2. **speed 的 test_count 语义**  
   - `speed` 的 `-t` 表示「整轮扫描 `/media` 的次数」；`read_speed`/`write_speed` 的 `-t` 表示「每设备上的测试轮数」。已在上述命令说明表中区分。

3. **read_speed 的 test_count 默认值**  
   - 控制台默认 `test_count = -1`（无限轮），帮助中已说明「-1=infinite loop, default」；若底层 `read_speed_test` 为无限轮，不加 `-t` 时可能长时间不退出，属预期行为。

4. **-t 校验**（已修复）  
   - `speed` 已支持 `-t -1` 表示无限循环：仅当 `-t 0` 时报错，`-t -1` 或其它负数均视为无限轮。

5. **文档与帮助一致性**  
   - `CONSOLE_CMD` 的简短描述与各 `print_*_help()` 一致，README 已与当前实现对齐；后续若增加选项，建议同步更新帮助字符串与本文档。
