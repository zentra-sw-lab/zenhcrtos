__attribute__((weak)) void *__dso_handle;

#if 0
static void cpp_do_global_dtors(void)
{
       unsigned long nptrs = (unsigned long)__DTOR_LIST__[0];
       unsigned int i;

       if (nptrs == (unsigned long)-1) {
               for (nptrs = 0; __DTOR_LIST__[nptrs + 1] != 0; nptrs++)
                       ;
       }

       for (i = 1; i <= nptrs; i++) {
               __DTOR_LIST__[i]();
       }
}
#endif

/**
 * @brief Register destructor for a global object
 *
 * @param destructor the global object destructor function
 * @param objptr global object pointer
 * @param dso Dynamic Shared Object handle for shared libraries
 *
 * Function does nothing at the moment, assuming the global objects
 * do not need to be deleted
 *
 * @retval 0 on success.
 */

int __cxa_atexit(void (*destructor)(void *), void *objptr, void *dso)
{
        (void)(destructor);
        (void)(objptr);
        (void)(dso);
        return 0;
}
