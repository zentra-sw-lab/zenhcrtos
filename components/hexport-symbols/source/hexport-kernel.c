#include <kernel/hexport.h>

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include <time.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/time.h>
#include <sys/unistd.h>
#include <malloc.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <inttypes.h>
#include <kernel/dlfcn.h>
#include <dirent.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/statfs.h>
#include <regex.h>
#include <wchar.h>
#include <wctype.h>
#include <locale.h>

int __fixdfsi(double x);
unsigned int __fixunsdfsi(double x);
long long __divdi3(long long a, long long b);
long long __moddi3(long long a, long long b);
int __wrap_printf (const char *__restrict fmt, ...);

HEXPORT_SYMBOL(dlopen);
HEXPORT_SYMBOL(dlopen2);
HEXPORT_SYMBOL(dlsym);
HEXPORT_SYMBOL(dlclose);
HEXPORT_SYMBOL(dlversion);
HEXPORT_SYMBOL(dlversion2);
HEXPORT_SYMBOL(dlversion3);
HEXPORT_SYMBOL(dlnum);
HEXPORT_SYMBOL(dlsection);

HEXPORT_SYMBOL(printf);
HEXPORT_SYMBOL(__wrap_printf);
HEXPORT_SYMBOL(fprintf);
HEXPORT_SYMBOL(puts);
HEXPORT_SYMBOL(putchar);
HEXPORT_SYMBOL(gets);
HEXPORT_SYMBOL(getchar);
HEXPORT_SYMBOL(perror);
HEXPORT_SYMBOL(sscanf);

HEXPORT_SYMBOL(sprintf);
HEXPORT_SYMBOL(snprintf);

HEXPORT_SYMBOL(strcpy);
HEXPORT_SYMBOL(strncpy);
HEXPORT_SYMBOL(strlcpy);
HEXPORT_SYMBOL(strdup);
HEXPORT_SYMBOL(strndup);

HEXPORT_SYMBOL(strcat);
HEXPORT_SYMBOL(strncat);
HEXPORT_SYMBOL(strlcat);
HEXPORT_SYMBOL(strsep);

HEXPORT_SYMBOL(strcmp);
HEXPORT_SYMBOL(strncmp);
HEXPORT_SYMBOL(strcasecmp);
HEXPORT_SYMBOL(strncasecmp);

HEXPORT_SYMBOL(strchr);
HEXPORT_SYMBOL(strrchr);
HEXPORT_SYMBOL(strstr);
HEXPORT_SYMBOL(strcasestr);
HEXPORT_SYMBOL(strspn);
HEXPORT_SYMBOL(strcspn);

HEXPORT_SYMBOL(strlen);
HEXPORT_SYMBOL(strnlen);

HEXPORT_SYMBOL(strtok);
HEXPORT_SYMBOL(strtok_r);
HEXPORT_SYMBOL(strpbrk);
HEXPORT_SYMBOL(memchr);

HEXPORT_SYMBOL(strtol);
HEXPORT_SYMBOL(strtoll);
HEXPORT_SYMBOL(strtoul);
HEXPORT_SYMBOL(strtoull);
HEXPORT_SYMBOL(strtod);
HEXPORT_SYMBOL(strtold);
HEXPORT_SYMBOL(strtof);
HEXPORT_SYMBOL(strtoimax);
HEXPORT_SYMBOL(strtoumax);
HEXPORT_SYMBOL(atoll);
HEXPORT_SYMBOL(atol);
HEXPORT_SYMBOL(atoi);
HEXPORT_SYMBOL(atof);

HEXPORT_SYMBOL(isalnum);
HEXPORT_SYMBOL(isalpha);
HEXPORT_SYMBOL(isdigit);
HEXPORT_SYMBOL(isspace);
HEXPORT_SYMBOL(islower);
HEXPORT_SYMBOL(isprint);
HEXPORT_SYMBOL(ispunct);
HEXPORT_SYMBOL(isupper);
HEXPORT_SYMBOL(isxdigit);
HEXPORT_SYMBOL(isblank);
HEXPORT_SYMBOL(isgraph);
HEXPORT_SYMBOL(iscntrl);

HEXPORT_SYMBOL(tolower);
HEXPORT_SYMBOL(toupper);

HEXPORT_SYMBOL(mblen);
HEXPORT_SYMBOL(mbtowc);
HEXPORT_SYMBOL(wctomb);
HEXPORT_SYMBOL(mbstowcs);
HEXPORT_SYMBOL(wcsftime);
HEXPORT_SYMBOL(mbsrtowcs);
HEXPORT_SYMBOL(wcsrtombs);
HEXPORT_SYMBOL(mbsnrtowcs);
HEXPORT_SYMBOL(wcsnrtombs);

HEXPORT_SYMBOL(qsort);

HEXPORT_SYMBOL(malloc);
HEXPORT_SYMBOL(calloc);
HEXPORT_SYMBOL(realloc);
HEXPORT_SYMBOL(free);
HEXPORT_SYMBOL(memalign);
HEXPORT_SYMBOL(memcpy);
HEXPORT_SYMBOL(memset);
HEXPORT_SYMBOL(memcmp);
HEXPORT_SYMBOL(memmove);
HEXPORT_SYMBOL(bcmp);
HEXPORT_SYMBOL(bcopy);
HEXPORT_SYMBOL(bsearch);
HEXPORT_SYMBOL(bzero);

HEXPORT_SYMBOL(strerror);
HEXPORT_SYMBOL(__locale_ctype_ptr);
HEXPORT_SYMBOL(rand);
HEXPORT_SYMBOL(srand);
HEXPORT_SYMBOL(time);
HEXPORT_SYMBOL(clock_gettime);
HEXPORT_SYMBOL(gettimeofday);
HEXPORT_SYMBOL(usleep);
HEXPORT_SYMBOL(__errno);
HEXPORT_SYMBOL(_impure_ptr);
HEXPORT_SYMBOL(access);
HEXPORT_SYMBOL(mkdir);
HEXPORT_SYMBOL(opendir);
HEXPORT_SYMBOL(closedir);
HEXPORT_SYMBOL(readdir);
HEXPORT_SYMBOL(seekdir);
HEXPORT_SYMBOL(stat);
HEXPORT_SYMBOL(statfs);
HEXPORT_SYMBOL(telldir);
HEXPORT_SYMBOL(remove);
HEXPORT_SYMBOL(rename);
HEXPORT_SYMBOL(open);
HEXPORT_SYMBOL(read);
HEXPORT_SYMBOL(write);
HEXPORT_SYMBOL(close);
HEXPORT_SYMBOL(fopen);
HEXPORT_SYMBOL(lseek);
HEXPORT_SYMBOL(fread);
HEXPORT_SYMBOL(fwrite);
HEXPORT_SYMBOL(ftell);
HEXPORT_SYMBOL(fseeko);
HEXPORT_SYMBOL(ftello);
HEXPORT_SYMBOL(fflush);
HEXPORT_SYMBOL(fclose);
HEXPORT_SYMBOL(fsync);
HEXPORT_SYMBOL(fstat);
HEXPORT_SYMBOL(fileno);
HEXPORT_SYMBOL(ioctl);
HEXPORT_SYMBOL(abs);
HEXPORT_SYMBOL(labs);
HEXPORT_SYMBOL(llabs);

#ifdef CONFIG_NET
#include <arpa/inet.h>
HEXPORT_SYMBOL(ntohs);
HEXPORT_SYMBOL(ntohl);
HEXPORT_SYMBOL(htons);
HEXPORT_SYMBOL(htonl);
HEXPORT_SYMBOL(inet_addr);
HEXPORT_SYMBOL(inet_aton);
HEXPORT_SYMBOL(inet_ntoa);
HEXPORT_SYMBOL(inet_pton);
HEXPORT_SYMBOL(inet_ntop);
HEXPORT_SYMBOL(getsockname);
#endif

HEXPORT_SYMBOL(__divdi3);
HEXPORT_SYMBOL(__moddi3);
HEXPORT_SYMBOL(__fixunsdfsi);
HEXPORT_SYMBOL(__fixdfsi);


#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#include <freertos/queue.h>

HEXPORT_SYMBOL(vTaskEnterCritical);
HEXPORT_SYMBOL(vTaskExitCritical);
HEXPORT_SYMBOL(uxInterruptNesting);
HEXPORT_SYMBOL(xQueueCreateMutexStatic);
HEXPORT_SYMBOL(xQueueSemaphoreTake);
HEXPORT_SYMBOL(xQueueGenericSend);
HEXPORT_SYMBOL(vPortCacheFlush);
HEXPORT_SYMBOL(vPortCacheInvalidate);
