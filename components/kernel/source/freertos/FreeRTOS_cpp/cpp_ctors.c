typedef void (*func_ptr) (void);

extern func_ptr __CTOR_LIST__[];
extern func_ptr __DTOR_LIST__[];

void __do_global_ctors_aux(void)
{
	unsigned long nptrs = (unsigned long)__CTOR_LIST__[0];
	unsigned int i;

	if (nptrs == (unsigned long)-1) {
		for (nptrs = 0; __CTOR_LIST__[nptrs + 1] != 0; nptrs++)
			;
	}

	for (i = nptrs; i >= 1; i--) {
		__CTOR_LIST__[i]();
	}
}
