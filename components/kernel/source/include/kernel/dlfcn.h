#ifndef __HC_DLFCN_H__
#define __HC_DLFCN_H__

#ifdef __cplusplus
extern "C" {
#endif

// clang-format off
#define RTLD_LAZY       0x00000
#define RTLD_NOW        0x00001

#define RTLD_LOCAL      0x00000
#define RTLD_GLOBAL     0x10000

#define RTLD_DEFAULT    ((void*)1)
#define RTLD_NEXT       ((void*)2)
// clang-format on

/**
 * @brief 加载一个模块
 * @param filename：要加载的动态库的路径，不能为NULL
 * @param flags：加载的选项，无实际作用，仅为兼容性保留
 * @return 成功时返回一个非NULL指针，否则返回NULL
 */
void *dlopen(const char *filename, int flags);

/**
 * @brief 加载一个模块
 * @param module：要加载的动态库的内存地址,加载完成后，该内存可被释放
 * @param length：要加载的动态库的存存数据长度
 * @param flags：加载的选项，无实际作用，仅为兼容性保留
 * @return 成功时返回一个非NULL指针，否则返回NULL
 */
void *dlopen2(const void *module, size_t length, int flags);

/**
 * @brief 在模块中查找符号
 * @param handle：模块的句柄，不能为NULL
 * @param symbol：符号的名字，不能为NULL
 * @return 找到符号时返回指向该符号的指针，否则返回NULL
 * 
 * @note 对于C++符号：
 * - 如果符号使用extern "C"导出，可以直接使用原始名称查找
 * - 如果符号被名称修饰，此函数会尝试自动查找修饰后的名称（简化实现）
 * - 建议使用extern "C"导出符号以避免名称修饰问题
 */
void *dlsym(void *handle, const char *symbol);

#ifdef CONFIG_LIB_MODULES_CPP_SUPPORT
/**
 * @brief 在模块中查找C++符号（支持名称修饰）
 * @param handle：模块的句柄，不能为NULL
 * @param symbol：符号的名字（可以是原始名称或修饰后的名称），不能为NULL
 * @return 找到符号时返回指向该符号的指针，否则返回NULL
 * 
 * @note 此函数专门用于查找C++符号：
 * - 首先尝试直接查找（适用于extern "C"导出的符号）
 * - 如果失败，尝试查找名称修饰后的符号（简化实现）
 * - 对于复杂的C++符号（命名空间、模板等），建议使用extern "C"导出
 * 
 * @example
 * // 如果函数使用extern "C"导出：
 * extern "C" void my_function(void);
 * HEXPORT_SYMBOL_CPP(my_function);
 * 
 * // 查找时：
 * void *func = dlsym_cpp(handle, "my_function");  // 可以找到
 * 
 * // 如果函数没有使用extern "C"：
 * void my_function(void);  // 会被修饰为 _Z11my_functionv
 * HEXPORT_SYMBOL_CPP(my_function);
 * 
 * // 查找时：
 * void *func = dlsym_cpp(handle, "my_function");  // 会尝试查找 _Z11my_functionv
 */
void *dlsym_cpp(void *handle, const char *symbol);
#endif

/**
 * @brief 卸载一个模块
 * @param handle：模块的句柄，不能为NULL
 * @return 成功返回0，否则返回非0值
 */
int dlclose(void *handle);

/**
 * @brief 获取一个模块的版本
 * @param handle：模块的句柄，不能为NULL
 * @return 模块的版本号
 */
uint32_t dlversion(void *handle);

/**
 * @brief 获取一个模块的版本
 * @param buf：模块文件被读取到内存中的地址
 * @return 模块的版本号
 */
uint32_t dlversion2(const void *buf);

/**
 * @brief 获取一个模块的版本
 * @param filename：模块文件的路径
 * @return 模块的版本号
 */
uint32_t dlversion3(const char *filename);

/**
 * @brief 获取所有已打开的模块个数
 * @return 返回已打开模块个数
 */
int dlnum(void);


int dlsection(int module_idx, const char *section_name, unsigned long *start, unsigned long *end);

#ifdef __cplusplus
}
#endif

#endif
