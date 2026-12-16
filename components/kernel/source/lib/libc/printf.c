#include <generated/br2_autoconf.h>
#include <reent.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdarg.h>
#include <string.h>
#include <stdlib.h>
#include <linux/mutex.h>
#include <kernel/lib/fdt_api.h>

/* Preprocess format string, convert %zu to %lu, %zx to %lx, etc. */
static char *preprocess_format(const char *fmt)
{
	/* First check if 'z' is present, if not no processing needed */
	if (!strchr(fmt, 'z')) {
		return NULL;
	}

	size_t len = strlen(fmt);
	char *new_fmt = (char *)malloc(len * 2 + 1); /* Worst case: every character could be % */
	if (!new_fmt) {
		return NULL;
	}

	const char *src = fmt;
	char *dst = new_fmt;

	while (*src) {
		if (*src == '%') {
			*dst++ = *src++;

			/* Handle flags and width */
			while (*src && (strchr("-+ #0", *src) || (*src >= '0' && *src <= '9') || *src == '*')) {
				*dst++ = *src++;
			}

			/* Handle precision */
			if (*src == '.') {
				*dst++ = *src++;
				while (*src && ((*src >= '0' && *src <= '9') || *src == '*')) {
					*dst++ = *src++;
				}
			}

			/* Handle length modifier z, convert to l */
			if (*src == 'z') {
				src++; /* Skip 'z' */
				if (*src == 'u' || *src == 'd' || *src == 'i' || *src == 'o' || *src == 'x' || *src == 'X' || *src == 'p') {
					*dst++ = 'l'; /* Replace z with l */
					if (*src) {
						*dst++ = *src++;
					}
				} else {
					/* If z is not followed by expected character, keep as is */
					*dst++ = 'z';
					if (*src) {
						*dst++ = *src++;
					}
				}
			} else {
				/* Other length modifiers (l, ll, h, hh, etc.) remain unchanged */
				if (*src == 'l' || *src == 'h' || *src == 'L') {
					*dst++ = *src++;
					if ((*(dst-1) == 'l' || *(dst-1) == 'h') && *src == *(dst-1)) {
						*dst++ = *src++; /* ll or hh */
					}
				}
				/* Copy format specifier */
				if (*src) {
					*dst++ = *src++;
				}
			}
		} else {
			*dst++ = *src++;
		}
	}
	*dst = '\0';

	return new_fmt;
}

int __wrap_printf (const char *__restrict fmt, ...)
{
#ifndef BR2_PACKAGE_PREBUILTS_USBDRIVER_TTYUSB
	//taskENTER_CRITICAL();
#endif
	int ret;
	va_list ap;
	struct _reent *ptr = _REENT;
	char *processed_fmt = preprocess_format(fmt);

	_REENT_SMALL_CHECK_INIT(ptr);
	va_start(ap, fmt);
	ret = _vfprintf_r(ptr, _stdout_r(ptr), processed_fmt ? processed_fmt : fmt, ap);
	va_end(ap);

	if (processed_fmt) {
		free(processed_fmt);
	}
#ifndef BR2_PACKAGE_PREBUILTS_USBDRIVER_TTYUSB
	//taskEXIT_CRITICAL();
#endif
	return ret;
}

/* Directly define dprintf to support %zu (no linker wrapper needed) */
int dprintf(int fd, const char *__restrict fmt, ...)
{
	int ret;
	va_list ap;
	struct _reent *ptr = _REENT;
	char *processed_fmt = preprocess_format(fmt);

	_REENT_SMALL_CHECK_INIT(ptr);
	va_start(ap, fmt);
	ret = _vdprintf_r(ptr, fd, processed_fmt ? processed_fmt : fmt, ap);
	va_end(ap);

	if (processed_fmt) {
		free(processed_fmt);
	}

	return ret;
}
