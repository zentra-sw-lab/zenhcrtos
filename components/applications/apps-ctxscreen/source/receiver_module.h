#ifndef CTXSCREEN_RECEIVER_MODULE_H
#define CTXSCREEN_RECEIVER_MODULE_H

#include <ctxscreen_api.h>

extern const ctxscreen_module_api_t *ctxscreen_api;

/* Called on the application's control thread before a receiver is created. */
int ctxscreen_load_module(void);

#endif
