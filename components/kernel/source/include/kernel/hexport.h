#ifndef __HC_DL_EXPORT_H
#define __HC_DL_EXPORT_H

#ifdef __cplusplus
extern "C" {
#endif

typedef struct HKernelSymbol {
	unsigned long value;
	const char *name;
} HKernelSymbol;

#define HSTRINGIFY(sym) _HSTRINGIFY(sym)
#define _HSTRINGIFY(sym) #sym

#define __visible __attribute__((externally_visible))
#define __used __attribute__((__used__))

#define __HEXPORT_SYMBOL(sym, sec)                                                                                     \
	extern typeof(sym) sym;                                                                                        \
	static const char __kstrtab_##sym[] __attribute__((section("__ksymtab_strings"), aligned(1))) =                \
		HSTRINGIFY(sym);                                                                                       \
	extern const HKernelSymbol __ksymtab_##sym;                                                                    \
	__visible const HKernelSymbol __ksymtab_##sym __used                                                           \
		__attribute__((section("___ksymtab" sec "+" #sym), unused)) = { (unsigned long)&sym, __kstrtab_##sym }

/**
 * @brief Export a symbol for dynamic module loading (C and C++)
 * 
 * This macro exports a symbol so it can be found by dlsym() in dynamically
 * loaded modules.
 * 
 * For C code:
 * @code
 * void my_function(void) { }
 * HEXPORT_SYMBOL(my_function);
 * @endcode
 * 
 * For C++ code, the function MUST be declared with extern "C" to avoid
 * name mangling:
 * @code
 * extern "C" void my_function(void) { }
 * HEXPORT_SYMBOL(my_function);
 * @endcode
 * 
 * Or use HEXPORT_SYMBOL_CPP() which provides a helper for C++ functions.
 * 
 * @param sym The symbol (function or variable) to export
 */
#define HEXPORT_SYMBOL(sym) __HEXPORT_SYMBOL(sym, "")

#ifdef __cplusplus

/**
 * @brief Export a C++ function for dynamic module loading
 * 
 * This macro is a convenience wrapper for exporting C++ functions.
 * It ensures the function is declared with extern "C" linkage to avoid
 * name mangling, making it accessible via dlsym().
 * 
 * Usage:
 * @code
 * // In header file:
 * #ifdef __cplusplus
 * extern "C" {
 * #endif
 * void my_cpp_function(int arg);
 * #ifdef __cplusplus
 * }
 * #endif
 * 
 * // In implementation file:
 * extern "C" void my_cpp_function(int arg) {
 *     // Implementation
 * }
 * HEXPORT_SYMBOL_CPP(my_cpp_function);
 * @endcode
 * 
 * Note: The function MUST be declared with extern "C" linkage.
 * This macro only exports the symbol; it does not change the function's
 * linkage. If you forget extern "C", the symbol will be mangled and
 * dlsym() will not find it.
 * 
 * @param sym The C++ function to export (must have extern "C" linkage)
 */
#define HEXPORT_SYMBOL_CPP(sym) HEXPORT_SYMBOL(sym)

/**
 * @brief Helper macro to declare and export a C++ function with C linkage
 * 
 * This macro helps declare a C++ function with extern "C" linkage and
 * export it in one step. Use this when you want to export a C++ function
 * that should be callable from C code or via dlsym().
 * 
 * Usage:
 * @code
 * // Declare and export in one step:
 * HEXPORT_SYMBOL_CPP_DECLARE(void, my_function, (int arg));
 * 
 * // Implement:
 * extern "C" void my_function(int arg) {
 *     // Implementation
 * }
 * HEXPORT_SYMBOL_CPP(my_function);
 * @endcode
 * 
 * @param ret_type Return type of the function
 * @param name Function name
 * @param params Function parameters in parentheses, e.g., (int a, int b)
 */
#define HEXPORT_SYMBOL_CPP_DECLARE(ret_type, name, params) \
	extern "C" ret_type name params

} /* extern "C" */
#endif /* __cplusplus */

#endif /* __HC_DL_EXPORT_H */
