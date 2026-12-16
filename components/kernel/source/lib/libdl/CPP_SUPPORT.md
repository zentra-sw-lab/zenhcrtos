# C++ 动态库加载支持说明

## 概述

本文档说明 RTOS 动态库加载器（`dlfcn.c`）对 C++ 编写的动态库的支持情况。经过改进，系统现在支持基本的 C++ 动态库加载，包括静态构造函数/析构函数和符号导出。

## 配置

### 启用 C++ 支持

通过 menuconfig 启用 C++ 支持：

```
Libraries → Enable loadable module support → C++ support for loadable modules
```

或者直接在编译时定义宏：

```c
#define CONFIG_LIB_MODULES_CPP_SUPPORT
```

## 已支持的功能

### 1. C++ 静态构造函数/析构函数支持

**功能描述**：
- 支持 C++ 全局对象的构造函数和析构函数
- 在模块加载时（`dlopen`）自动调用 `.init_array` 中的构造函数
- 在模块卸载时（`dlclose`）自动调用 `.fini_array` 中的析构函数（逆序）

**实现细节**：
- 构造函数按正序调用（符合 C++ ABI 规范）
- 析构函数按逆序调用（符合 C++ ABI 规范）
- 如果模块没有 `.init_array` 或 `.fini_array` 段（纯 C 模块），不会报错

**使用示例**：

```cpp
// 在模块中定义全局对象
class MyClass {
public:
    MyClass() {
        printf("MyClass constructor called\n");
    }
    ~MyClass() {
        printf("MyClass destructor called\n");
    }
};

// 全局对象会在 dlopen 时自动构造，dlclose 时自动析构
MyClass g_myObject;

// 导出函数
extern "C" void my_function(void) {
    g_myObject.doSomething();
}
HEXPORT_SYMBOL_CPP(my_function);
```

### 2. 符号导出宏改进

**功能描述**：
- 提供了 C++ 友好的符号导出宏
- 头文件支持在 C++ 代码中包含
- 提供了辅助宏帮助声明和导出 C++ 函数

**可用的宏**：

1. **`HEXPORT_SYMBOL(sym)`**：基础导出宏，适用于 C 和 C++（需要 `extern "C"`）
2. **`HEXPORT_SYMBOL_CPP(sym)`**：C++ 专用导出宏（语义更清晰）
3. **`HEXPORT_SYMBOL_CPP_DECLARE(ret_type, name, params)`**：辅助声明宏

**使用示例**：

```cpp
// 方式1：使用 extern "C" + HEXPORT_SYMBOL_CPP（推荐）
#ifdef __cplusplus
extern "C" {
#endif
void my_function(int arg);
#ifdef __cplusplus
}
#endif

extern "C" void my_function(int arg) {
    // 实现
}
HEXPORT_SYMBOL_CPP(my_function);

// 方式2：使用辅助宏
HEXPORT_SYMBOL_CPP_DECLARE(void, my_function, (int arg));

extern "C" void my_function(int arg) {
    // 实现
}
HEXPORT_SYMBOL_CPP(my_function);
```

### 3. C++ 名称修饰处理

**功能描述**：
- `dlsym()` 函数现在支持自动查找 C++ 修饰后的符号名
- 提供了 `dlsym_cpp()` 函数专门用于查找 C++ 符号
- 实现了简化的名称修饰功能（基于 Itanium ABI）

**实现限制**：
- 只支持简单函数名（无命名空间、无复杂类型）
- 不支持模板、重载函数等复杂情况
- **强烈建议使用 `extern "C"` 导出符号以避免名称修饰问题**

**使用示例**：

```cpp
// 在模块中导出（使用 extern "C"，推荐）
extern "C" void my_function(void) { }
HEXPORT_SYMBOL_CPP(my_function);

// 在应用程序中查找
void *handle = dlopen("module.cmod", RTLD_LAZY);
void (*func)(void) = (void (*)(void))dlsym(handle, "my_function");  // 可以直接找到

// 或者使用 dlsym_cpp（如果函数没有 extern "C"）
void (*func)(void) = (void (*)(void))dlsym_cpp(handle, "my_function");
```

## 链接脚本支持

### kmodule.ld 配置

链接脚本 `components/ld/kmodule.ld` 已经配置支持 C++：

- **`.init_array` 段**：C++ 静态构造函数数组
- **`.fini_array` 段**：C++ 静态析构函数数组
- 使用 `KEEP` 确保这些段不会被链接器优化掉
- 使用 `SORT` 确保按优先级正确排序

## 完整使用示例

### 模块代码（module.cpp）

```cpp
#include <stdio.h>
#include <kernel/hexport.h>

// 全局对象
class ModuleObject {
public:
    ModuleObject() {
        printf("[Module] ModuleObject constructor\n");
    }
    ~ModuleObject() {
        printf("[Module] ModuleObject destructor\n");
    }
    void doWork() {
        printf("[Module] ModuleObject::doWork()\n");
    }
};

static ModuleObject g_moduleObj;

// 导出函数（使用 extern "C" 避免名称修饰）
#ifdef __cplusplus
extern "C" {
#endif

void module_init_function(void) {
    printf("[Module] module_init_function called\n");
    g_moduleObj.doWork();
}

void module_cleanup_function(void) {
    printf("[Module] module_cleanup_function called\n");
}

#ifdef __cplusplus
}
#endif

// 导出符号
HEXPORT_SYMBOL_CPP(module_init_function);
HEXPORT_SYMBOL_CPP(module_cleanup_function);
```

### 应用程序代码（app.c）

```c
#include <kernel/dlfcn.h>
#include <stdio.h>

int main(void) {
    // 加载模块
    void *handle = dlopen("/path/to/module.cmod", RTLD_LAZY);
    if (!handle) {
        printf("Failed to load module\n");
        return -1;
    }
    
    // 查找符号
    void (*init_func)(void) = (void (*)(void))dlsym(handle, "module_init_function");
    if (init_func) {
        init_func();
    }
    
    // 卸载模块（会自动调用析构函数）
    dlclose(handle);
    
    return 0;
}
```

## 不支持的功能

### 1. C++ 异常处理（Exception Handling）

**不支持原因**：
- 系统编译选项禁用了异常处理（`-fno-exceptions`）
- 缺少异常处理运行时（`__cxa_throw`、`__gxx_personality` 等）
- 缺少栈展开器（unwinder）实现
- 实现复杂度高（约 40KB 代码），可靠性风险大
- 在 RTOS 环境中不推荐使用异常处理

**影响**：
- 模块中**不能使用 `throw`/`catch`**
- 模块中**不能使用 `try`/`catch` 块**
- 如果模块代码包含异常处理，编译时需要添加 `-fno-exceptions`

**替代方案**：
- 使用错误码返回
- 使用断言检查
- 使用状态机设计

### 2. RTTI（运行时类型信息）

**不支持原因**：
- 系统编译选项禁用了 RTTI（`-fno-rtti`）
- RTTI 需要额外的运行时支持
- 在资源受限的 RTOS 环境中不推荐

**影响**：
- 模块中**不能使用 `typeid` 操作符**
- 模块中**不能使用 `dynamic_cast`**
- 如果模块代码包含 RTTI，编译时需要添加 `-fno-rtti`

**替代方案**：
- 使用虚函数和基类指针
- 使用显式的类型标识符

### 3. 复杂的 C++ 名称修饰

**不支持原因**：
- 当前实现只支持简单的名称修饰（`_Z` + 长度 + 名称）
- 完整的名称解修饰需要 libstdc++ 的 `cxxabi.h` 支持

**不支持的情况**：
- 命名空间函数（如 `namespace::function`）
- 模板函数（如 `template<T> void func()`）
- 重载函数
- 复杂类型参数

**建议**：
- **始终使用 `extern "C"` 导出符号**
- 这样可以避免所有名称修饰问题

### 4. 跨模块异常传播

**不支持原因**：
- 异常处理本身不支持
- 跨模块异常传播需要复杂的 unwinder 实现

**影响**：
- 不能在模块中抛出异常并在应用程序中捕获
- 不能在应用程序中抛出异常并在模块中捕获

### 5. 虚函数表（VTable）的特殊处理

**当前状态**：
- 基本的虚函数调用应该可以工作（如果编译器正确生成 vtable）
- 但**没有特殊的 vtable 初始化支持**
- **没有验证 vtable 的正确性**

**建议**：
- 如果遇到虚函数相关问题，需要进一步测试和调试

## 编译要求

### 模块编译选项

编译 C++ 模块时，需要确保：

1. **启用 C++ 支持**（如果使用 C++ 特性）：
   ```makefile
   CXXFLAGS += -std=c++11  # 或更高版本
   ```

2. **禁用异常和 RTTI**（推荐，与系统一致）：
   ```makefile
   CXXFLAGS += -fno-exceptions -fno-rtti
   ```

3. **使用模块链接脚本**：
   ```makefile
   LDFLAGS += -T $(KERNEL_SOURCE)/ld/kmodule.ld
   ```

### 示例 Makefile

```makefile
# 模块编译示例
module-y = module.o

module.o: module.cpp
	$(CXX) $(CXXFLAGS) -fno-exceptions -fno-rtti -c $< -o $@

# 链接模块
module.cmod: module.o
	$(LD) -r -T $(KERNEL_SOURCE)/ld/kmodule.ld $< -o $@
```

## 最佳实践

### 1. 符号导出

**推荐做法**：
```cpp
// ✅ 推荐：使用 extern "C" 导出
extern "C" void my_function(void) { }
HEXPORT_SYMBOL_CPP(my_function);
```

**不推荐做法**：
```cpp
// ❌ 不推荐：直接导出 C++ 函数（会被名称修饰）
void my_function(void) { }
HEXPORT_SYMBOL_CPP(my_function);  // 符号名会被修饰，难以查找
```

### 2. 全局对象

**推荐做法**：
```cpp
// ✅ 推荐：使用全局对象，构造函数/析构函数会自动调用
class MyClass {
    // ...
};
static MyClass g_instance;  // 自动初始化和清理
```

### 3. 错误处理

**推荐做法**：
```cpp
// ✅ 推荐：使用错误码返回
extern "C" int my_function(int *result) {
    if (error_condition) {
        return -1;  // 错误码
    }
    *result = value;
    return 0;  // 成功
}
```

**不推荐做法**：
```cpp
// ❌ 不支持：使用异常处理
extern "C" int my_function(void) {
    if (error_condition) {
        throw std::runtime_error("error");  // 不支持！
    }
    return 0;
}
```

### 4. 类型信息

**推荐做法**：
```cpp
// ✅ 推荐：使用虚函数和基类
class Base {
public:
    virtual void doWork() = 0;
};

class Derived : public Base {
public:
    void doWork() override { }
};
```

**不推荐做法**：
```cpp
// ❌ 不支持：使用 RTTI
Base *ptr = getObject();
if (typeid(*ptr) == typeid(Derived)) {  // 不支持！
    // ...
}
Derived *d = dynamic_cast<Derived*>(ptr);  // 不支持！
```

## 测试建议

### 1. 基本功能测试

测试 C++ 模块的基本加载和符号查找：

```cpp
// test_module.cpp
#include <kernel/hexport.h>

class TestClass {
public:
    TestClass() { printf("TestClass constructed\n"); }
    ~TestClass() { printf("TestClass destructed\n"); }
};

static TestClass g_test;

extern "C" void test_function(void) {
    printf("test_function called\n");
}
HEXPORT_SYMBOL_CPP(test_function);
```

### 2. 全局对象测试

验证全局对象的构造和析构：

```cpp
// 创建多个全局对象，验证调用顺序
class Obj1 { public: Obj1() { printf("Obj1\n"); } };
class Obj2 { public: Obj2() { printf("Obj2\n"); } };
class Obj3 { public: Obj3() { printf("Obj3\n"); } };

static Obj1 g_obj1;
static Obj2 g_obj2;
static Obj3 g_obj3;
// 构造函数应该按 Obj1, Obj2, Obj3 顺序调用
// 析构函数应该按 Obj3, Obj2, Obj1 逆序调用
```

### 3. 符号查找测试

测试符号查找功能：

```c
void *handle = dlopen("module.cmod", RTLD_LAZY);
void *sym1 = dlsym(handle, "function_name");      // 直接查找
void *sym2 = dlsym_cpp(handle, "function_name");  // C++ 查找
```

## 已知限制

1. **名称修饰支持有限**：只支持简单函数名，复杂情况建议使用 `extern "C"`

2. **异常处理不支持**：模块中不能使用异常，需要使用错误码等替代方案

3. **RTTI 不支持**：不能使用 `typeid` 和 `dynamic_cast`

4. **虚函数表**：基本支持，但没有特殊的验证和初始化机制

5. **跨模块依赖**：模块可以依赖内核和其他模块的符号，但需要确保符号正确导出

## 故障排查

### 问题1：符号查找失败

**症状**：`dlsym()` 返回 `NULL`

**可能原因**：
- 符号没有使用 `HEXPORT_SYMBOL` 导出
- 符号使用了名称修饰，但没有使用 `extern "C"`

**解决方法**：
- 检查符号是否使用 `HEXPORT_SYMBOL_CPP` 导出
- 确保函数使用 `extern "C"` 链接
- 使用 `nm` 或 `objdump` 检查模块中的实际符号名

### 问题2：全局对象未初始化

**症状**：全局对象的构造函数没有被调用

**可能原因**：
- 模块链接脚本没有包含 `.init_array` 段
- 编译时使用了 `-fno-constructors` 选项

**解决方法**：
- 确保使用 `kmodule.ld` 链接脚本
- 检查编译选项，确保没有禁用构造函数

### 问题3：模块加载失败

**症状**：`dlopen()` 返回 `NULL`

**可能原因**：
- 模块格式错误
- 符号解析失败（未定义的符号）

**解决方法**：
- 检查模块文件格式
- 使用 `readelf` 或 `objdump` 检查模块的符号表
- 确保所有依赖的符号都已导出

## 总结

### 已实现的功能

✅ C++ 静态构造函数/析构函数支持  
✅ 符号导出宏改进（C++ 友好）  
✅ C++ 名称修饰处理（简化实现）  
✅ 链接脚本支持（`.init_array`/`.fini_array`）  

### 不支持的功能

❌ C++ 异常处理（`throw`/`catch`）  
❌ RTTI（`typeid`/`dynamic_cast`）  
❌ 复杂的名称修饰（命名空间、模板等）  
❌ 跨模块异常传播  

### 推荐做法

1. **始终使用 `extern "C"` 导出符号**，避免名称修饰问题
2. **使用错误码返回**，而不是异常处理
3. **使用虚函数**，而不是 RTTI
4. **测试全局对象的构造和析构**，确保正确初始化

## 相关文件

- **实现文件**：`components/kernel/source/lib/libdl/dlfcn.c`
- **头文件**：`components/kernel/source/include/kernel/dlfcn.h`
- **符号导出**：`components/kernel/source/include/kernel/hexport.h`
- **链接脚本**：`components/ld/kmodule.ld`
- **配置选项**：`components/kernel/source/lib/Kconfig`

## 版本历史

- **v1.0** (当前版本)
  - 添加 C++ 静态构造函数/析构函数支持
  - 改进符号导出宏
  - 添加 C++ 名称修饰处理（简化实现）
  - 完善链接脚本支持


