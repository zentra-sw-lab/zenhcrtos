#include <generated/br2_autoconf.h>
#include <string.h>
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdbool.h>
#include <kernel/io.h>
#include <kernel/ld.h>
#include <linux/mutex.h>
#include <kernel/hexport.h>
#include <kernel/dlfcn.h>
#ifdef CONFIG_LIB_CONSOLE
#include <kernel/lib/console.h>
#endif

#include <kernel/lib/lzma.h>
#include <kernel/lib/gzip.h>
#ifdef BR2_PACKAGE_LIBLZO
#include <lzo1x.h>
#endif

#include "dlelf.h"

#ifdef CONFIG_LIB_MODULES

#define NDEBUG 1

#if NDEBUG
#define LOG_E(FMT, ...) printf("[ELF: error  ] " FMT "\r\n", ##__VA_ARGS__)
#define LOG_I(...)
#define LOG_W(...)
#else
#define LOG_E(FMT, ...) printf("[ELF: error  ] " FMT "\r\n", ##__VA_ARGS__)
#define LOG_I(FMT, ...) printf("[ELF: info   ] " FMT "\r\n", ##__VA_ARGS__)
#define LOG_W(FMT, ...) printf("[ELF: warning] " FMT "\r\n", ##__VA_ARGS__)
#endif

#define TYPE_CAST(T, V) ((T)(V))
#define MKTAG(a,b,c,d) ((a) | ((b) << 8) | ((c) << 16) | ((unsigned)(d) << 24))

static DEFINE_MUTEX(modules_lock);

static const HKernelSymbol *const g_kernel_symbols = TYPE_CAST(HKernelSymbol *, &__kernel_symbol_start);
static const HKernelSymbol *const g_kernel_symbols_end = TYPE_CAST(HKernelSymbol *, &__kernel_symbol_end);

typedef int (*DlmoduleEntryFunc)(int argc, char **argv);

typedef struct {
	char magic[4];
	uint32_t comp;
	uint32_t crc;
	uint32_t size;
	uint32_t version;
	uint32_t reserved[3];
} ModuleHeader;

typedef struct DlModule {
	struct DlModule *next;
	struct DlModule *prev;
	uint32_t refcount;

	uint8_t stat;
	uint32_t vstart_addr;

	DlmoduleEntryFunc entry;

	void *mem_space;
	uint32_t mem_size;

	// symbol table num
	unsigned int nsym;
	HKernelSymbol *syms;

	unsigned long initcall_start;
	unsigned long initcall_end;

	unsigned long consoleinit_start;
	unsigned long consoleinit_end;

	unsigned long adec_start;
	unsigned long adec_end;

	unsigned long vdec_start;
	unsigned long vdec_end;

#ifdef CONFIG_LIB_MODULES_CPP_SUPPORT
	/* C++ static constructors/destructors */
	unsigned long init_array_start;
	unsigned long init_array_end;
	unsigned long fini_array_start;
	unsigned long fini_array_end;
#endif

	uint32_t crc;
	uint32_t version;
} DlModule;

typedef struct MipsHi16 {
	struct MipsHi16 *next;
	Elf32_Addr *addr;
	Elf32_Addr val;
} MipsHi16;

typedef struct RelocationInfo {
	MipsHi16 *list;
} RelocationInfo;

static DlModule *g_modules;
static int g_nb_modules;

static int dlmodule_load_relocated_object(DlModule *module, long int, uint8_t *module_ptr);

static inline void free_relocation_chain(MipsHi16 *l)
{
	while (l) {
		MipsHi16 *next = l->next;
		free(l);
		l = next;
	}
}

static inline unsigned int find_sec(Elf32_Shdr *shdrs, Elf32_Ehdr *header, uint8_t *module_ptr, const char *name)
{
	uint8_t *shstrtab = module_ptr + shdrs[header->e_shstrndx].sh_offset;
	for (unsigned int i = 1; i < header->e_shnum; i++) {
		Elf32_Shdr *shdr = &shdrs[i];
		/* Alloc bit cleared means "ignore it." */
		const char *str = shstrtab + shdr->sh_name;
		LOG_I("section %s, id: %u", str, i);
		if ((shdr->sh_flags & SHF_ALLOC) && strcmp(str, name) == 0)
			return i;
	}
	return 0;
}

static inline void *section_objs(DlModule *module, uint8_t *module_ptr, const char *name, size_t object_size,
				 unsigned int *num)
{
	Elf32_Ehdr *header = TYPE_CAST(Elf32_Ehdr *, module_ptr);
	Elf32_Shdr *shdrs = TYPE_CAST(Elf32_Shdr *, TYPE_CAST(uint8_t *, module_ptr) + header->e_shoff);

	unsigned int sec = find_sec(shdrs, header, module_ptr, name);

	/* Section 0 has sh_addr 0 and sh_size 0. */
	*num = shdrs[sec].sh_size / object_size;
	LOG_I("id: %u, size: %lu", sec, shdrs[sec].sh_size);
	return TYPE_CAST(void *, shdrs[sec].sh_addr);
}

static inline int section_region(DlModule *module, uint8_t *module_ptr, const char *name, unsigned long *section_start, unsigned long *section_end)
{
	Elf32_Ehdr *header = TYPE_CAST(Elf32_Ehdr *, module_ptr);
	Elf32_Shdr *shdrs = TYPE_CAST(Elf32_Shdr *, TYPE_CAST(uint8_t *, module_ptr) + header->e_shoff);

	unsigned int sec = find_sec(shdrs, header, module_ptr, name);
	if (sec == 0)
		return -1;

	*section_start = shdrs[sec].sh_addr;
	*section_end = shdrs[sec].sh_addr + shdrs[sec].sh_size;
	return 0;
}

#ifdef CONFIG_LIB_CONSOLE
static void dlconsole_register_init_cmds(DlModule *module, const char *cmd)
{
	struct console_init_cmd *cmd_start = (struct console_init_cmd *)module->consoleinit_start;
	struct console_init_cmd *cmd_end = (struct console_init_cmd *)module->consoleinit_end;
	struct console_init_cmd *p;
	struct console_cmd *parent;

	for (p = cmd_start; p < cmd_end; p++) {
		if (strcmp(p->cmd, cmd))
			continue;

		if (p->initialized)
			continue;

		if (p->parent) {
			dlconsole_register_init_cmds(module, p->parent);
			parent = console_find_cmd(p->parent);
			console_register_cmd(parent, p->cmd, p->callback, p->mode, p->help);
			LOG_I("register cmd %s\r\n", p->cmd);
			p->initialized = true;
			return;
		} else {
			console_register_cmd(NULL, p->cmd, p->callback, p->mode, p->help);
			LOG_I("register cmd %s\r\n", p->cmd);
			p->initialized = true;
			return;
		}
	}

	return;
}
#endif

static int check_module_header(ModuleHeader *header)
{
	static const char compressed_module_file_header_magic[4] = { '\x7f', 'C', 'M', 'F' };
	if (memcmp(header->magic, compressed_module_file_header_magic, 4) != 0) {
		LOG_E("compressed module file magic error: %x %x %x %x", header->magic[0], header->magic[1],
		      header->magic[2], header->magic[3]);
		return -1;
	}
	return 0;
}

static int load_module_header(FILE *fp, ModuleHeader *header)
{
	if (fseek(fp, 0, SEEK_SET) != 0)
		return -1;
	if (fread(header, sizeof(*header), 1, fp) < 1)
		return -1;
	if (check_module_header(header))
		return -1;
	return 0;
}

static inline uint8_t *load_image(FILE *fp, size_t *plen)
{
	uint8_t *image_ptr = NULL;
	long int length = 0;

	if (fseek(fp, 0, SEEK_END) != 0)
		return NULL;

	length = ftell(fp);
	if (length < 0)
		return NULL;

	if (fseek(fp, 0, SEEK_SET) != 0)
		return NULL;

	image_ptr = malloc(length);
	if (image_ptr == NULL) {
		LOG_E("image_ptr malloc failed for size %ld", length);
		return NULL;
	}

	size_t read_count = fread(image_ptr, length, 1, fp);
	if (read_count < 1) {
		free(image_ptr);
		return NULL;
	}

	*plen = length;
	return image_ptr;
}

static uint8_t *decompress_module_data(const uint8_t *image_data, size_t image_size, size_t *plen)
{
	ModuleHeader header = { 0 };

	memcpy(&header, image_data, sizeof(header));

	if (check_module_header(&header))
		return NULL;

	int rc = -1;
	unsigned long decomp_zimage = 0;
	uint32_t uncompressed_size = header.size;
	*plen = uncompressed_size;
	(void)decomp_zimage;

	uint8_t *uncompressed_data = (uint8_t *)malloc(uncompressed_size * sizeof(uint8_t));
	if (uncompressed_data == NULL)
		return NULL;

	uint8_t *compressed_data = (uint8_t *)image_data + sizeof(ModuleHeader);
	size_t compressed_data_size = image_size - sizeof(ModuleHeader);

	switch (header.comp) {
#ifdef CONFIG_LIB_GZIP
	case MKTAG('G', 'Z', 'I', 'P'):
		rc = gunzip((void *)uncompressed_data, uncompressed_size, compressed_data,
			    (unsigned long *)&compressed_data_size);
		break;
#endif
#ifdef CONFIG_LIB_LZMA
	case MKTAG('L', 'Z', 'M', 'A'):
		rc = lzmaBuffToBuffDecompress((unsigned char *)uncompressed_data, (unsigned long *)&uncompressed_size,
					      compressed_data, compressed_data_size);
		break;
#endif
#ifdef BR2_PACKAGE_LIBLZO
	case MKTAG('L', 'Z', 'O', 'X'):
		rc = lzo1x_decompress((const unsigned char *)compressed_data, compressed_data_size,
				      (void *)uncompressed_data, &decomp_zimage, NULL);
		break;
#endif
	default:
		rc = -1;
		break;
	}

	if (rc == 0)
		return uncompressed_data;

	free(uncompressed_data);
	return NULL;
}

static void dlset_version(uint8_t *handle, uint32_t version)
{
	DlModule *module = (DlModule *)handle;
	module->version = version;
}

static void dlset_crc(uint8_t *handle, uint32_t crc)
{
	DlModule *module = (DlModule *)handle;
	module->crc = crc;
}

static void *dlopen_real(uint8_t *module_ptr, size_t length)
{
	DlModule *new_module = NULL;

#if !NDEBUG
	LOG_I("g_kernel_symbols %p - g_kernel_symbol_end %p = %ld", g_kernel_symbols, g_kernel_symbols_end,
	      g_kernel_symbols - g_kernel_symbols_end);

	for (const HKernelSymbol *cur_sym = g_kernel_symbols; cur_sym < g_kernel_symbols_end; ++cur_sym) {
		LOG_I("symbol: %s, value: %lu", cur_sym->name, cur_sym->value);
	}
	LOG_I("dlopen start");
#endif

	// check ELF header
	Elf32_Ehdr *header = TYPE_CAST(Elf32_Ehdr *, module_ptr);
	if (memcmp(header->e_ident, ELFMAG, SELFMAG) != 0) {
		LOG_E("magic error: %x %x %x %x", header->e_ident[0], header->e_ident[1], header->e_ident[2],
		      header->e_ident[3]);
		goto error;
	}

	// check ELF class
	if (header->e_ident[EI_CLASS] != ELFCLASS32 && header->e_ident[EI_CLASS] != ELFCLASS64) {
		LOG_E("class error");
		goto error;
	}

	new_module = (DlModule *)malloc(sizeof(DlModule));
	if (new_module == NULL) {
		LOG_E("out of memory");
		goto error;
	}
	memset(new_module, 0, sizeof(DlModule));

	if (header->e_type != ET_REL) {
		LOG_E("unsupport ELF type");
		goto error;
	}

	int ret = 0;
	ret = dlmodule_load_relocated_object(new_module, length, module_ptr);
	if (ret != 0) {
		goto error;
	}

	++new_module->refcount;
	if (g_modules)
		g_modules->prev = new_module;
	new_module->next = g_modules;
	g_modules = new_module;
	g_nb_modules++;

#if !NDEBUG
	for (const HKernelSymbol *cur_sym = new_module->syms; cur_sym < (new_module->syms + new_module->nsym); ++cur_sym) {
		LOG_I("export symbol: %s, value: %lu", cur_sym->name, cur_sym->value);
	}
#endif
	{
		struct mod_init *mod_start = (struct mod_init *)new_module->initcall_start;
		struct mod_init *mod_end = (struct mod_init *)new_module->initcall_end;
		struct mod_init *p;
		for (p = mod_start; p < mod_end; p++) {
			if (p->init) {
				int res = p->init();
				(void)res;
				LOG_I("module init %s, ret = %d", p->name, res);
			}
		}
	}

#ifdef CONFIG_LIB_MODULES_CPP_SUPPORT
	/* Call C++ static constructors (.init_array)
	 * These are called in forward order, as specified by the C++ ABI
	 */
	{
		typedef void (*ctor_func)(void);
		ctor_func *ctor_start = (ctor_func *)new_module->init_array_start;
		ctor_func *ctor_end = (ctor_func *)new_module->init_array_end;
		ctor_func *p;

		if (ctor_start && ctor_end && ctor_start < ctor_end) {
			LOG_I("Calling C++ static constructors (%lu functions)", (unsigned long)(ctor_end - ctor_start));
			for (p = ctor_start; p < ctor_end; p++) {
				if (*p) {
					LOG_I("C++ constructor: %p", (void *)*p);
					(*p)();
				}
			}
		}
	}
#endif

#ifdef CONFIG_LIB_CONSOLE
	{
		struct console_init_cmd *cmd_start = (struct console_init_cmd *)new_module->consoleinit_start;
		struct console_init_cmd *cmd_end = (struct console_init_cmd *)new_module->consoleinit_end;
		struct console_init_cmd *p;
		for (p = cmd_start; p < cmd_end; p++) {
			if (p->initialized)
				continue;
			dlconsole_register_init_cmds(new_module, p->cmd);
		}
	}
#endif

	return g_modules;

error:
	if (new_module)
		free(new_module);
	LOG_E("Loading module failed!");
	return NULL;
}

static void *find_module(ModuleHeader *header)
{
	void *module = NULL;
	for (DlModule *cur = g_modules; cur; cur = cur->next) {
		if (cur->crc == header->crc) {
			++cur->refcount;
			module = TYPE_CAST(void *, cur);
			break;
		}
	}
	return module;
}

static void *__dlopen2(const void *buf, size_t buf_length, int flags)
{
	uint8_t *module_data = NULL;
	ModuleHeader header = { 0 };
	uint8_t *module_ptr = NULL;
	size_t length;
	void *module = NULL;

#if !NDEBUG
	LOG_I("Loading module from memory: %p\n", buf);
	LOG_I("g_kernel_symbols %p - g_kernel_symbol_end %p = %ld", g_kernel_symbols, g_kernel_symbols_end,
	      g_kernel_symbols - g_kernel_symbols_end);
	for (const HKernelSymbol *cur_sym = g_kernel_symbols; cur_sym < g_kernel_symbols_end; ++cur_sym) {
		LOG_I("symbol: %s, value: %lu", cur_sym->name, cur_sym->value);
	}
	LOG_I("dlopen start");
#endif
	memcpy(&header, buf, sizeof(header));

	module = find_module(&header);
	if (module)
		return module;

	length = buf_length;
	module_data = (uint8_t *)buf;

	if (header.comp == MKTAG('N', 'O', 'N', 'E')) {
		module = dlopen_real(module_data + sizeof(ModuleHeader), length - sizeof(ModuleHeader));
	} else {
		module_ptr = decompress_module_data(module_data, buf_length, &length);
		if (module_ptr == NULL) {
			LOG_E("decompress module failed!");
			goto error;
		}
		module = dlopen_real(module_ptr, length);
	}

	if (module_ptr)
		free(module_ptr);
	if (module == NULL) {
		LOG_E("dlopen failed!");
	} else {
		dlset_version(module, header.version);
		dlset_crc(module, header.crc);
	}

	return module;

error:
	if (module_ptr)
		free(module_ptr);
	return NULL;
}

void *dlopen2(const void *buf, size_t buf_length, int flags)
{
	mutex_lock(&modules_lock);
	void *ret = __dlopen2(buf, buf_length, flags);
	mutex_unlock(&modules_lock);
	return ret;
}

static void *__dlopen(const char *filename, int flags)
{
	FILE *fp = NULL;
	uint8_t *module_data = NULL;
	ModuleHeader header = { 0 };
	uint8_t *module_ptr = NULL;
	size_t length;
	void *module = NULL;

#if !NDEBUG
	LOG_I("Loading module from file: %s\n", filename);
	LOG_I("g_kernel_symbols %p - g_kernel_symbol_end %p = %ld", g_kernel_symbols, g_kernel_symbols_end,
	      g_kernel_symbols - g_kernel_symbols_end);
	for (const HKernelSymbol *cur_sym = g_kernel_symbols; cur_sym < g_kernel_symbols_end; ++cur_sym) {
		LOG_I("symbol: %s, value: %lu", cur_sym->name, cur_sym->value);
	}
	LOG_I("dlopen start");
#endif

	fp = fopen(filename, "rb");
	if (fp == NULL)
		goto error;

	if (load_module_header(fp, &header)) {
		LOG_E("load module header failed!");
		goto error;
	}

	module = find_module(&header);
	if (module) {
		fclose(fp);
		return module;
	}

	size_t module_data_size = 0;
	module_data = load_image(fp, &module_data_size);
	if (module_data == NULL) {
		LOG_E("load module failed!");
		goto error;
	}

	fclose(fp);
	fp = NULL;

	length = module_data_size;

	if (header.comp == MKTAG('N', 'O', 'N', 'E')) {
		module = dlopen_real(module_data + sizeof(ModuleHeader), length - sizeof(ModuleHeader));
	} else {
		module_ptr = decompress_module_data(module_data, module_data_size, &length);
		if (module_ptr == NULL) {
			LOG_E("decompress module failed!");
			goto error;
		}
		free(module_data);
		module_data = NULL;
		module = dlopen_real(module_ptr, length);
	}

	if (module == NULL) {
		LOG_E("%s: dlopen failed!", filename);
	} else {
		dlset_version(module, header.version);
		dlset_crc(module, header.crc);
	}

	if (module_ptr)
		free(module_ptr);
	if (module_data)
		free(module_data);

	return module;

error:
	if (fp)
		fclose(fp);
	if (module_data)
		free(module_data);
	if (module_ptr)
		free(module_ptr);
	return NULL;
}

void *dlopen(const char *filename, int flags)
{
	mutex_lock(&modules_lock);
	void *ret = __dlopen(filename, flags);
	mutex_unlock(&modules_lock);
	return ret;
}

static inline void *bisearch_symbol(size_t num, const HKernelSymbol *syms, const char *sym)
{
	size_t l = 0;
	size_t r = num;
	while (l < r) {
		size_t mid = l + (r - l) / 2;
		const HKernelSymbol *s = &syms[mid];
		int res = strcmp(s->name, sym);
		if (res > 0) {
			r = mid;
		} else if (res < 0) {
			l = mid + 1;
		} else
			return TYPE_CAST(void *, s->value);
	}
	return NULL;
}

static inline void *lookup_symbol(DlModule *module, const char *sym)
{
	return bisearch_symbol(module->nsym, module->syms, sym);
}

#ifdef CONFIG_LIB_MODULES_CPP_SUPPORT
/**
 * @brief Simple C++ name mangling helper (Itanium ABI, simplified)
 *
 * This function provides a simplified implementation of C++ name mangling
 * for common cases. It only handles simple function names without namespaces
 * or complex types.
 *
 * For full C++ support, use extern "C" linkage when exporting symbols.
 *
 * @param name Function name (e.g., "foo")
 * @param buf Buffer to store mangled name
 * @param buflen Buffer length
 * @return 0 on success, -1 on error
 */
static int simple_cpp_mangle(const char *name, char *buf, size_t buflen)
{
	/* Simple Itanium ABI mangling: _Z + length + name */
	size_t len = strlen(name);
	if (len == 0 || len > 255) {
		return -1;
	}

	/* Check buffer size: "_Z" + length (1-3 digits) + name + '\0' */
	if (buflen < 2 + 3 + len + 1) {
		return -1;
	}

	/* Format: _Z + length + name */
	snprintf(buf, buflen, "_Z%zu%s", len, name);
	return 0;
}

/**
 * @brief Try to find C++ mangled symbol
 *
 * Attempts to find a symbol by trying common C++ mangling patterns.
 * This is a best-effort approach and may not work for all cases.
 *
 * @param module Module to search
 * @param sym Original symbol name
 * @return Symbol value if found, NULL otherwise
 */
static inline void *lookup_symbol_cpp(DlModule *module, const char *sym)
{
	void *result = NULL;
	char mangled[256];

	/* First, try direct lookup (in case symbol is exported with extern "C") */
	result = lookup_symbol(module, sym);
	if (result) {
		return result;
	}

	/* Try simple mangling: _Z + length + name */
	if (simple_cpp_mangle(sym, mangled, sizeof(mangled)) == 0) {
		result = lookup_symbol(module, mangled);
		if (result) {
			LOG_I("Found C++ mangled symbol: %s -> %s", sym, mangled);
			return result;
		}
	}

	return NULL;
}
#endif /* CONFIG_LIB_MODULES_CPP_SUPPORT */

int dlnum(void)
{
	return g_nb_modules;
}

int dlsection(int module_idx, const char *section_name, unsigned long *start, unsigned long *end)
{
	mutex_lock(&modules_lock);
	int ret = -1;
	int i = 0;
	DlModule *cur = g_modules;
	for (i = 0; (i < g_nb_modules) && cur; cur = cur->next, i++) {
		if (i == module_idx)
			break;
	}

	if (i == module_idx && cur) {
		if (!strcmp(section_name, "__kadec")) {
			*start = cur->adec_start;
			*end = cur->adec_end;
			ret = 0;
		} else if (!strcmp(section_name, "__kvdec")) {
			*start = cur->vdec_start;
			*end = cur->vdec_end;
			ret = 0;
		} else {
			printf("not support section %s\r\n", section_name);
		}
	}

	mutex_unlock(&modules_lock);
	return ret;
}

void *dlsym(void *pmodule, const char *sym)
{
	assert(pmodule && sym);
	DlModule *module = TYPE_CAST(DlModule *, pmodule);
	void *result = lookup_symbol(module, sym);

#ifdef CONFIG_LIB_MODULES_CPP_SUPPORT
	/* If direct lookup failed, try C++ mangled name (best-effort) */
	if (!result) {
		result = lookup_symbol_cpp(module, sym);
	}
#endif

	return result;
}

#ifdef CONFIG_LIB_MODULES_CPP_SUPPORT
void *dlsym_cpp(void *pmodule, const char *sym)
{
	assert(pmodule && sym);
	mutex_lock(&modules_lock);
	DlModule *module = TYPE_CAST(DlModule *, pmodule);
	void *result = lookup_symbol_cpp(module, sym);
	mutex_unlock(&modules_lock);
	return result;
}
#endif

int dlclose(void *pmodule)
{
	assert(pmodule);
	mutex_lock(&modules_lock);
	DlModule *module = TYPE_CAST(DlModule *, pmodule);
	--module->refcount;
	if (!module->refcount) {
#ifdef CONFIG_LIB_MODULES_CPP_SUPPORT
		/* Call C++ static destructors (.fini_array)
		 * These must be called in reverse order, as specified by the C++ ABI
		 * Destructors are called BEFORE module exit functions
		 */
		{
			typedef void (*dtor_func)(void);
			dtor_func *dtor_start = (dtor_func *)module->fini_array_start;
			dtor_func *dtor_end = (dtor_func *)module->fini_array_end;
			dtor_func *p;

			if (dtor_start && dtor_end && dtor_start < dtor_end) {
				LOG_I("Calling C++ static destructors (%lu functions)", (unsigned long)(dtor_end - dtor_start));
				for (p = dtor_end - 1; p >= dtor_start; p--) {
					if (*p) {
						LOG_I("C++ destructor: %p", (void *)*p);
						(*p)();
					}
				}
			}
		}
#endif

		{
			struct mod_init *mod_start = (struct mod_init *)module->initcall_start;
			struct mod_init *mod_end = (struct mod_init *)module->initcall_end;
			struct mod_init *p;
			if (mod_start < mod_end) {
				for (p = mod_end - 1; p >= mod_start; p--) {
					if (p->exit) {
						int res = p->exit();
						(void)res;
						LOG_I("module exit %s, ret = %d\n", p->name, res);
					}
				}
			}
		}

#ifdef CONFIG_LIB_CONSOLE
		{
			struct console_init_cmd *cmd_start = (struct console_init_cmd *)module->consoleinit_start;
			struct console_init_cmd *cmd_end = (struct console_init_cmd *)module->consoleinit_end;
			struct console_init_cmd *p;
			if (cmd_start < cmd_end) {
				for (p = cmd_end - 1; p >= cmd_start; p--) {
					console_unregister_cmd(p->cmd);
				}
			}
		}
#endif
		free(module->mem_space);
		module->mem_size = 0;
		module->mem_space = NULL;
		module->nsym = 0;
		module->syms = NULL;

		if (module->prev) {
			module->prev->next = module->next;
		}
		if (module->next) {
			module->next->prev = module->prev;
		}
		if (!module->prev) {
			g_modules = module->next;
		}

		free(module);
		g_nb_modules--;
	}
	mutex_unlock(&modules_lock);
	return 0;
}

static int dlmodule_relocate_rela(DlModule *module, Elf32_Addr *where, Elf32_Rel *rel, Elf32_Addr sym_val)
{
	switch (ELF32_R_TYPE(rel->r_info)) {
	case R_MIPS_NONE:
		break;
	case R_MIPS_32:
		*where = sym_val;
		break;
	case R_MIPS_26:
		if (sym_val & 0x03) {
			LOG_E("dengerous R_MIPS_26 RELArelocation");
			return -1;
		}
		if ((sym_val & 0xf0000000) != ((TYPE_CAST(Elf32_Addr, where) + 4) & 0xf0000000)) {
			LOG_E("relocation overflow");
			return -1;
		}
		*where = (*where & ~0x03ffffff) | ((sym_val >> 2) & 0x03ffffff);
		break;
	case R_MIPS_HI16:
		*where = (*where & 0xffff0000) | ((TYPE_CAST(long long, sym_val) + 0x8000LL) >> 16) & 0xffff;
		break;
	case R_MIPS_LO16:
		*where = (*where & 0xffff0000) | (sym_val & 0xffff);
		break;
	default:
		LOG_E("unknown relocation type %d", ELF32_R_TYPE(rel->r_info));
		break;
	}
}

static int dlmodule_relocate(DlModule *module, RelocationInfo *info, Elf32_Addr *where, Elf32_Rel *rel,
			     Elf32_Addr sym_val)
{
	switch (ELF32_R_TYPE(rel->r_info)) {
	case R_MIPS_NONE:
		break;
	case R_MIPS_32:
		*where += sym_val;
		break;
	case R_MIPS_26:
		if (sym_val & 0x03) {
			LOG_E("dengerous R_MIPS_26 RELArelocation");
			return -1;
		}
		if ((sym_val & 0xf0000000) != ((TYPE_CAST(Elf32_Addr, where) + 4) & 0xf0000000)) {
			LOG_E("relocation overflow");
			return -1;
		}
		*where = (*where & ~0x03ffffff) | ((*where + (sym_val >> 2)) & 0x03ffffff);
		break;
	case R_MIPS_HI16: {
		// 由于不知道进位的情况，因而我们将这些信息先存起来，在对应的LO16处理
		MipsHi16 *n = (MipsHi16 *)malloc(sizeof(MipsHi16));
		if (n == NULL) {
			LOG_E("allocate MipsHi16 node failed");
			return -1;
		}
		n->addr = where;
		n->val = sym_val;
		n->next = info->list;
		info->list = n;
		break;
	}
	case R_MIPS_LO16: {
		uint64_t insnlo = *where;
		Elf32_Addr vallo = ((insnlo & 0xffff) ^ 0x8000) - 0x8000;
		Elf32_Addr val;
		MipsHi16 *l = info->list;
		if (l) {
			while (l != NULL) {
				if (sym_val != l->val) {
					goto out_danger;
				}

				uint64_t insn = *l->addr;
				val = ((insn & 0xffff) << 16) + vallo;
				val += sym_val;

				val = ((val >> 16) + ((val & 0x8000) != 0)) & 0xffff;
				insn = (insn & ~0xffff) | val;
				*(l->addr) = insn;
				MipsHi16 *next = l->next;
				free(l);
				l = next;
			}

			info->list = NULL;
		}

		val = sym_val + vallo;
		insnlo = (insnlo & ~0xffff) | (val & 0xffff);
		*where = insnlo;
		break;
	out_danger:
		free_relocation_chain(l);
		info->list = NULL;
		LOG_E("dangerous R_MIPS_LO16 REL relocation\n");
		break;
	}
	default:
		LOG_E("unknown relocate type %d", ELF32_R_TYPE(rel->r_info));
		return -1;
		break;
	}
	return 0;
}

#ifndef ARCH_SHF_SMALL
#define ARCH_SHF_SMALL (0)
#endif

static inline long get_offset(unsigned int *size, Elf32_Shdr *s)
{
	long ret = ALIGN(*size, s->sh_addralign ? s->sh_addralign : 1);
	*size = ret + s->sh_size;
	return ret;
}

static inline unsigned int layout_sections(uint8_t *module_ptr)
{
	unsigned int size = 0;
	/* NOTE: all executable code must be the first section
          * in this array; otherwise modify the text_size
          * finder in the two loops below */
	static unsigned long const masks[][2] = {
		{ SHF_EXECINSTR | SHF_ALLOC, ARCH_SHF_SMALL },
		{ SHF_ALLOC, SHF_WRITE | ARCH_SHF_SMALL },
		{ SHF_WRITE | SHF_ALLOC, ARCH_SHF_SMALL },
		{ ARCH_SHF_SMALL | SHF_ALLOC, 0 },
	};

	Elf32_Ehdr *header = TYPE_CAST(Elf32_Ehdr *, module_ptr);
	Elf32_Shdr *shdrs = TYPE_CAST(Elf32_Shdr *, module_ptr + header->e_shoff);

	for (unsigned int i = 0; i < header->e_shnum; ++i)
		shdrs[i].sh_entsize = ~0UL;

	for (unsigned int m = 0; m < (sizeof(masks) / sizeof(masks[0])); ++m) {
		for (unsigned int i = 0; i < header->e_shnum; ++i) {
			Elf32_Shdr *s = &shdrs[i];
			if ((s->sh_flags & masks[m][0]) != masks[m][0] || (s->sh_flags & masks[m][1]) ||
			    (s->sh_entsize != ~0UL))
				continue;
			s->sh_entsize = get_offset(&size, s);
			LOG_I("sec: %u, sh_size: %lu, entsize: %lu", i, s->sh_size, s->sh_entsize);
		}
	}

	return size;
}

static inline int move_module(uint8_t *dest, long int file_len, const uint8_t *module_ptr)
{
	Elf32_Ehdr *header = TYPE_CAST(Elf32_Ehdr *, module_ptr);
	Elf32_Shdr *shdrs = TYPE_CAST(Elf32_Shdr *, module_ptr + header->e_shoff);

	for (unsigned int i = 1; i < header->e_shnum; ++i) {
		uint8_t *sec_dest = dest + shdrs[i].sh_entsize;
		if (!(shdrs[i].sh_flags & SHF_ALLOC))
			continue;
		if (!IS_NOPROG(shdrs[i])) {
			LOG_I("copy section: %u, from %p to %p", i, module_ptr + shdrs[i].sh_offset, sec_dest);
			memcpy(sec_dest, module_ptr + shdrs[i].sh_offset, shdrs[i].sh_size);
		}
		shdrs[i].sh_addr = TYPE_CAST(Elf32_Addr, sec_dest);
	}
}

static inline int rewrite_section_headers(DlModule *module, unsigned long len, Elf32_Ehdr *header, Elf32_Shdr *shdrs)
{
	shdrs[0].sh_addr = 0;
	for (unsigned int i = 0; i < header->e_shnum; ++i) {
		Elf32_Shdr *shdr = &shdrs[i];
		if (shdr->sh_type != SHT_NOBITS && len < shdr->sh_offset + shdr->sh_size) {
			LOG_E("module len %lu truncated\n", len);
			return -1;
		}

		shdr->sh_addr = TYPE_CAST(Elf32_Addr, header) + shdr->sh_offset;
	}

	return 0;
}

static inline int simplify_symbols(const DlModule *mod, Elf32_Ehdr *header, Elf32_Shdr *shdr)
{
	unsigned int sym_tab_idx = 0;
	uint8_t *strtab = NULL;
	for (unsigned int i = 0; i < header->e_shnum; ++i) {
		if (shdr[i].sh_type == SHT_SYMTAB) {
			sym_tab_idx = i;
			strtab = TYPE_CAST(uint8_t *, header) + shdr[shdr[i].sh_link].sh_offset;
			break;
		}
	}
	if (!(sym_tab_idx && strtab))
		return -1;

	Elf32_Shdr *symsec = &shdr[sym_tab_idx];
	Elf32_Sym *sym = TYPE_CAST(Elf32_Sym *, symsec->sh_addr);
	int ret = 0;
	for (unsigned int i = 1; i < symsec->sh_size / sizeof(Elf32_Sym); ++i) {
		const char *name = TYPE_CAST(char *, strtab + sym[i].st_name);
		switch (sym[i].st_shndx) {
		case SHN_COMMON:
			LOG_W("please compile with -fno-common");
			ret = -1;
			break;
		case SHN_ABS:
			LOG_I("absolute symbol: %#08lx", sym[i].st_value);
			break;
		case SHN_UNDEF: {
			LOG_I("lookup symbol: %s", name);

			void *value = NULL;
			for (DlModule *cur = g_modules; cur; cur = cur->next) {
				value = lookup_symbol(cur, name);
				if (value) {
					sym[i].st_value = TYPE_CAST(unsigned long, value);
					goto finded;
				}
#ifdef CONFIG_LIB_MODULES_CPP_SUPPORT
				/* Try C++ mangled name in loaded modules */
				value = lookup_symbol_cpp(cur, name);
				if (value) {
					sym[i].st_value = TYPE_CAST(unsigned long, value);
					LOG_I("Found C++ mangled symbol in module: %s", name);
					goto finded;
				}
#endif
			}

			size_t const g_kernel_symbols_num = g_kernel_symbols_end - g_kernel_symbols;
			value = bisearch_symbol(g_kernel_symbols_num, g_kernel_symbols, name);
			if (value) {
				sym[i].st_value = TYPE_CAST(unsigned long, value);
				goto finded;
			}

#ifdef CONFIG_LIB_MODULES_CPP_SUPPORT
			/* Try C++ mangled name for kernel symbols */
			{
				char mangled[256];
				if (simple_cpp_mangle(name, mangled, sizeof(mangled)) == 0) {
					value = bisearch_symbol(g_kernel_symbols_num, g_kernel_symbols, mangled);
					if (value) {
						sym[i].st_value = TYPE_CAST(unsigned long, value);
						LOG_I("Found C++ mangled kernel symbol: %s -> %s", name, mangled);
						goto finded;
					}
				}
			}
#endif

			LOG_E("unknown symbol %s", name);
			ret = -1;
			continue;
		finded:
			do {
				LOG_I("value of symbol %s is %lu", name, sym[i].st_value);
			} while (0);
		} break;
		default:
			sym[i].st_value += shdr[sym[i].st_shndx].sh_addr;
			break;
		}
	}
	return ret;
}

static inline int apply_relocate(DlModule *module, Elf32_Shdr *shdr, uint32_t index, RelocationInfo *info)
{
	Elf32_Rel *rel = TYPE_CAST(Elf32_Rel *, shdr[index].sh_addr);
	Elf32_Sym *symtab = TYPE_CAST(Elf32_Sym *, shdr[shdr[index].sh_link].sh_addr);
	uint8_t *strtab = TYPE_CAST(uint8_t *, shdr[shdr[shdr[index].sh_link].sh_link].sh_addr);
	uint32_t nr_reloc = TYPE_CAST(uint32_t, shdr[index].sh_size / sizeof(Elf32_Rel));

	(void)strtab;
	(void)nr_reloc;

	for (uint32_t i = 0; i < nr_reloc; ++i) {
		Elf32_Sym *sym = &symtab[ELF32_R_SYM(rel->r_info)];
		Elf32_Addr addr = sym->st_value;
		Elf32_Addr *location = TYPE_CAST(Elf32_Addr *, TYPE_CAST(uint8_t *, shdr[shdr[index].sh_info].sh_addr) +
								       rel->r_offset);
		LOG_I("relocate symbol %s shndx %u, rel %p, location %p, addr %#lx, sh_addr: %#lx, rel->r_offset: %#lx",
		      strtab + sym->st_name, sym->st_shndx, rel, location, addr,
		      shdr[shdr[index].sh_info].sh_addr, rel->r_offset);
		if (TYPE_CAST(Elf32_Addr, location) & 0x3) {
			LOG_W("location is not 4 align: %p", location);
		} else {
			if (dlmodule_relocate(module, info, location, rel, addr) != 0) {
				LOG_E("relocate failed, offset: %lx, info: %ld", rel->r_info, ELF32_R_SYM(rel->r_info));
				return -1;
			}
		}
		++rel;
	}
	return 0;
}

static inline int apply_relocate_add(DlModule *module, Elf32_Shdr *shdr, uint32_t index)
{
	Elf32_Rel *rel = TYPE_CAST(Elf32_Rel *, shdr[index].sh_addr);
	Elf32_Sym *symtab = TYPE_CAST(Elf32_Sym *, shdr[shdr[index].sh_link].sh_addr);
	uint8_t *strtab = TYPE_CAST(uint8_t *, shdr[shdr[shdr[index].sh_link].sh_link].sh_addr);
	uint32_t nr_reloc = TYPE_CAST(uint32_t, shdr[index].sh_size / sizeof(Elf32_Rel));

	(void)strtab;
	(void)nr_reloc;

	for (uint32_t i = 0; i < nr_reloc; ++i) {
		Elf32_Sym *sym = &symtab[ELF32_R_SYM(rel->r_info)];
		Elf32_Addr addr = sym->st_value;
		Elf32_Addr *location = TYPE_CAST(Elf32_Addr *, TYPE_CAST(uint8_t *, shdr[shdr[index].sh_info].sh_addr) +
								       rel->r_offset);
		LOG_I("relocate symbol %s shndx %u, rel %p, location %p, addr %#lx, sh_addr: %#lx, rel->r_offset: %#lx",
		      strtab + sym->st_name, sym->st_shndx, rel, location, addr,
		      shdr[shdr[index].sh_info].sh_addr, rel->r_offset);
		if (TYPE_CAST(Elf32_Addr, location) & 0x3) {
			LOG_W("location is not 4 align: %p", location);
		} else {
			if (dlmodule_relocate_rela(module, location, rel, addr) != 0) {
				LOG_E("relocate failed, offset: %lx, info: %ld", rel->r_info, ELF32_R_SYM(rel->r_info));
				return -1;
			}
		}
		++rel;
	}
	return 0;
}

static int dlmodule_load_relocated_object(DlModule *module, long int file_len, uint8_t *module_ptr)
{
	assert(module != NULL && module_ptr != NULL);

	Elf32_Ehdr *header = TYPE_CAST(Elf32_Ehdr *, module_ptr);
	Elf32_Shdr *shdr = TYPE_CAST(Elf32_Shdr *, module_ptr + header->e_shoff);
	if (rewrite_section_headers(module, file_len, header, shdr)) {
		goto error;
	}

	uint32_t module_size = layout_sections(module_ptr);
	LOG_I("module size %lu", module_size);

	if (module_size == 0)
		return 0;

	module->vstart_addr = 0;
	module->mem_space = malloc(module_size);
	if (module->mem_space == NULL) {
		LOG_E("allocate space failed");
		goto error;
	}

	module->mem_size = module_size;

	memset(module->mem_space, 0, module_size);

	LOG_I("move module");
	if (move_module(module->mem_space, file_len, module_ptr)) {
		LOG_E("move module failed");
		goto error;
	}

	if (simplify_symbols(module, header, shdr)) {
		LOG_E("simplify symbols failed");
		goto error;
	}

	LOG_I("mem_space %p, mem_space_end %p", module->mem_space,
	      module->mem_space + module_size);

	LOG_I("get __ksymtab");
	module->syms = section_objs(module, module_ptr, "__ksymtab", sizeof(HKernelSymbol), &module->nsym);
	LOG_I("syms: %p, nsym: %u", module->syms, module->nsym);

	LOG_I("get __kinitcall");
	section_region(module, module_ptr, "__kinitcall", &module->initcall_start, &module->initcall_end);
	LOG_I("initcall_start: 0x%lx, initcall_end: 0x%lx", module->initcall_start, module->initcall_end);

	LOG_I("get __kconsoleinit");
	section_region(module, module_ptr, "__kconsoleinit", &module->consoleinit_start, &module->consoleinit_end);
	LOG_I("consoleinit_start: 0x%lx, consoleinit_end: 0x%lx", module->consoleinit_start, module->consoleinit_end);

	LOG_I("get __kadec");
	section_region(module, module_ptr, "__kadec", &module->adec_start, &module->adec_end);
	LOG_I("adec_start: 0x%lx, adec_end: 0x%lx", module->adec_start, module->adec_end);

	LOG_I("get __kvdec");
	section_region(module, module_ptr, "__kvdec", &module->vdec_start, &module->vdec_end);
	LOG_I("vdec_start: 0x%lx, vdec_end: 0x%lx", module->vdec_start, module->vdec_end);

#ifdef CONFIG_LIB_MODULES_CPP_SUPPORT
	/* Get C++ static constructors (.init_array) */
	LOG_I("get .init_array");
	if (section_region(module, module_ptr, ".init_array", &module->init_array_start, &module->init_array_end) == 0) {
		LOG_I("init_array_start: 0x%lx, init_array_end: 0x%lx", module->init_array_start, module->init_array_end);
	} else {
		/* .init_array section not found, initialize to NULL */
		module->init_array_start = 0;
		module->init_array_end = 0;
		LOG_I(".init_array section not found (C module or no global constructors)");
	}

	/* Get C++ static destructors (.fini_array) */
	LOG_I("get .fini_array");
	if (section_region(module, module_ptr, ".fini_array", &module->fini_array_start, &module->fini_array_end) == 0) {
		LOG_I("fini_array_start: 0x%lx, fini_array_end: 0x%lx", module->fini_array_start, module->fini_array_end);
	} else {
		/* .fini_array section not found, initialize to NULL */
		module->fini_array_start = 0;
		module->fini_array_end = 0;
		LOG_I(".fini_array section not found (C module or no global destructors)");
	}
#endif

	module->entry = NULL;

	// handle relocation section
	RelocationInfo info = { NULL };
	for (uint32_t index = 0; index < header->e_shnum; ++index) {
		if ((!IS_REL(shdr[index]) && !IS_RELA(shdr[index])))
			continue;

		unsigned int infosec = shdr[index].sh_info;
		if (!(shdr[infosec].sh_flags & SHF_ALLOC)) {
			LOG_I("skip rel sec: %lu", index);
			continue;
		}

		//uint8_t *shstrtab = TYPE_CAST(uint8_t *, shdr[header->e_shstrndx].sh_addr);
		uint32_t nr_reloc = TYPE_CAST(uint32_t, shdr[index].sh_size / sizeof(Elf32_Rel));
		(void)nr_reloc;

		LOG_I("rel sec index: %lu, num: %lu", index, nr_reloc);
		if (IS_REL(shdr[index])) {
			if (apply_relocate(module, shdr, index, &info)) {
				goto error;
			}
		} else if (IS_RELA(shdr[index])) {
			if (apply_relocate_add(module, shdr, index)) {
				goto error;
			}
		} else {
			LOG_E("[%s: %d] unreachable!", __FILE__, __LINE__);
			goto error;
		}
	}

	if (info.list != NULL) {
		LOG_E("lack of R_MIPS_LO16");
		free_relocation_chain(info.list);
		info.list = NULL;
		goto error;
	}

	cache_flush(TYPE_CAST(void *, module->mem_space), module->mem_size);
	icache_invalidate(TYPE_CAST(void *, module->mem_space), module->mem_size);

	return 0;

error:
	if (module->mem_space)
		free(module->mem_space);
	module->mem_space = 0;
	module->mem_size = 0;
	module->nsym = 0;
	module->syms = NULL;
	return -1;
}

uint32_t dlversion(void *handle)
{
	DlModule *module = (DlModule *)handle;
	return module->version;
}

uint32_t dlversion2(const void *buf)
{
	ModuleHeader *header = (ModuleHeader *)buf;
	if (!check_module_header(header))
		return header->version;
	return 0;
}

uint32_t dlversion3(const char *filename)
{
	FILE *fp = NULL;
	ModuleHeader header = { 0 };
	uint32_t version = 0;

	fp = fopen(filename, "rb");
	if (fp == NULL)
		return 0;
	if (!load_module_header(fp, &header))
		version = header.version;
	fclose(fp);
	return version;
}

#else
void *dlopen(const char *filename, int flags)
{
	return NULL;
}

void *dlopen2(const void *buf, size_t buf_length, int flags)
{
	return NULL;
}

void *dlsym(void *handle, const char *symbol)
{
	return NULL;
}

int dlclose(void *handle)
{
	return -1;
}

int dlnum(void)
{
	return 0;
}

int dlsection(int module_idx, const char *section_name, unsigned long *start, unsigned long *end)
{
	return -1;
}

uint32_t dlversion(void *handle)
{
	return 0;
}

uint32_t dlversion3(const char *filename)
{
	return 0;
}

uint32_t dlversion2(const void *buf)
{
	return 0;
}

#endif


#if 0
static void *mod1;
static void *mod2;
static void *mod3;
static void *mod4;
static int modopen_start(int argc, char *argv[])
{
	int ret = 1;

	mod1 = dlopen("/hcdemo_files/modtest1.cmod", RTLD_LAZY);
	printf("[LOAD SO TEST] mod1: %p\r\n", mod1);
	if (mod1 == NULL)
		goto err_ret;

	mod2 = dlopen("/hcdemo_files/modtest2.cmod", RTLD_LAZY);
	printf("[LOAD SO TEST] mod2: %p\r\n", mod2);
	if (mod2 == NULL)
		goto err_ret;

	mod3 = dlopen("/hcdemo_files/modtest3.cmod", RTLD_LAZY);
	printf("[LOAD SO TEST] mod3: %p\r\n", mod3);
	if (mod3 == NULL)
		goto err_ret;

	mod4 = dlopen("/hcdemo_files/modtest4.cmod", RTLD_LAZY);
	printf("[LOAD SO TEST] mod4: %p\r\n", mod4);
	if (mod4 == NULL)
		goto err_ret;

	int (*modtest1_func1)(int a, int b) = dlsym(mod1, "modtest1_func1");
	printf("[LOAD SO TEST] modtest1_func1: %p\r\n", modtest1_func1);
	if (modtest1_func1) {
		int result = modtest1_func1(114000, 514);
		printf("[LOAD SO TEST] modtest1_func1(114000,514)= %d\r\n", result);
	}

	int (*modtest2_funcc)(void) = dlsym(mod2, "modtest2_funcc");
	printf("[LOAD SO TEST] modtest2_funcc: %p\r\n", modtest2_funcc);
	if (modtest2_funcc) {
		int result = modtest2_funcc();
		printf("[LOAD SO TEST] modtest2_funcc()= %d\r\n", result);
	}

	int (*modtest2_func1)(int a, int b) = dlsym(mod2, "modtest2_func1");
	printf("[LOAD SO TEST] modtest2_func1: %p\r\n", modtest2_func1);
	if (modtest2_func1) {
		int result = modtest2_func1(114000, 514);
		printf("[LOAD SO TEST] modtest2_func1(114000, 514)= %d\r\n", result);
	}

	int (*modtest2_func_b)(int a, int b, int c) = dlsym(mod2, "modtest2_func_b");
	printf("[LOAD SO TEST] modtest2_func_b: %p\r\n", modtest2_func_b);
	if (modtest2_func_b) {
		int result = modtest2_func_b(110000, 4500, 14);
		printf("[LOAD SO TEST] modtest2_func_b(110000, 4500, 14)= %d\r\n", result);
	}

	int (*modtest2_func_d)(int a, int b) = dlsym(mod2, "modtest2_func_d");
	printf("[LOAD SO TEST] modtest2_func_d: %p\r\n", modtest2_func_d);
	if (modtest2_func_d) {
		int result = modtest2_func_d(114000, 514);
		printf("[LOAD SO TEST] modtest2_func_d(114000, 514)= %d\r\n", result);
	}

	char *(*modtest2_func_e)(const char *) = dlsym(mod2, "modtest2_func_e");
	printf("[LOAD SO TEST] modtest2_func_e: %p\r\n", modtest2_func_e);
	if (modtest2_func_e) {
		char *result = modtest2_func_e("hello, world");
		printf("[LOAD SO TEST] modtest2_func_e(\"hello, world\")= %s\r\n", result);
		free(result);
	}

	int (*modtest3_func1)(int a, int b) = dlsym(mod3, "modtest3_func1");
	printf("[LOAD SO TEST] modtest3_func1: %p\r\n", modtest3_func1);
	if (modtest3_func1) {
		int result = modtest3_func1(100, 200);
		printf("[LOAD SO TEST] modtest3_func1(\"100, 200\")= %d\r\n", result);
	}

	int (*modtest3a_func1)(int a, int b) = dlsym(mod3, "modtest3a_func1");
	printf("[LOAD SO TEST] modtest3a_func1: %p\r\n", modtest3a_func1);
	if (modtest3a_func1) {
		int result = modtest3a_func1(100, 200);
		printf("[LOAD SO TEST] modtest3a_func1(\"100, 200\")= %d\r\n", result);
	}

	int (*modtest4_func1)(int a, int b) = dlsym(mod4, "modtest4_func1");
	printf("[LOAD SO TEST] modtest4_func1: %p\r\n", modtest4_func1);
	if (modtest4_func1) {
		int result = modtest4_func1(100, 200);
		printf("[LOAD SO TEST] modtest4_func1(\"100, 200\")= %d\r\n", result);
	}

	int (*modtest4_func2)(int a, int b, int c) = dlsym(mod4, "modtest4_func2");
	printf("[LOAD SO TEST] modtest4_func2: %p\r\n", modtest4_func2);
	if (modtest4_func2) {
		int result = modtest4_func2(200, 300, 400);
		printf("[LOAD SO TEST] modtest4_func2(200, 300, 400)= %d\r\n", result);
	}

	ret = 0;

	return ret;

err_ret:
	if (mod1)
		dlclose(mod1);
	if (mod2)
		dlclose(mod2);
	if (mod3)
		dlclose(mod3);
	if (mod4)
		dlclose(mod4);

	mod1 = mod2 = mod3 = mod4 = NULL;
	return ret;
}

static int modclose_start(int argc, char *argv[])
{
	if (mod2)
		dlclose(mod2);
	if (mod1)
		dlclose(mod1);
	if (mod4)
		dlclose(mod4);
	if (mod3)
		dlclose(mod3);
	mod1 = mod2 = mod3 = mod4 = NULL;
	return 0;
}

CONSOLE_CMD(modopen, NULL, modopen_start, CONSOLE_CMD_MODE_SELF, "dynamic module load test entry")
CONSOLE_CMD(modclose, NULL, modclose_start, CONSOLE_CMD_MODE_SELF, "dynamic module load test entry")
#endif
