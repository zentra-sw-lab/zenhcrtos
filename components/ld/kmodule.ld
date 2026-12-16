/*
 * Common module linker script, always used when linking a module.
 * Archs are free to supply their own linker scripts.  ld will
 * combine them automatically.
 */
SECTIONS {
    /DISCARD/ : { *(.discard) }

    __ksymtab       0 : { *(SORT(___ksymtab+*)) }

    . = ALIGN(8);
    __kinitcall     0 : {
		KEEP(*(.initcall.early0.init))
		KEEP(*(.initcall.early1.init))
		KEEP(*(.initcall.early2.init))
		KEEP(*(.initcall.early3.init))
		KEEP(*(.initcall.early4.init))

		KEEP(*(.initcall.core0.init))
		KEEP(*(.initcall.core1.init))
		KEEP(*(.initcall.core2.init))
		KEEP(*(.initcall.core3.init))
		KEEP(*(.initcall.core4.init))

		KEEP(*(.initcall.postcore0.init))
		KEEP(*(.initcall.postcore1.init))
		KEEP(*(.initcall.postcore2.init))
		KEEP(*(.initcall.postcore3.init))
		KEEP(*(.initcall.postcore4.init))

		KEEP(*(.initcall.arch0.init))
		KEEP(*(.initcall.arch1.init))
		KEEP(*(.initcall.arch2.init))
		KEEP(*(.initcall.arch3.init))
		KEEP(*(.initcall.arch4.init))

		KEEP(*(.initcall.system0.init))
		KEEP(*(.initcall.system1.init))
		KEEP(*(.initcall.system2.init))
		KEEP(*(.initcall.system3.init))
		KEEP(*(.initcall.system4.init))

		KEEP(*(.initcall.driver0.init))
		KEEP(*(.initcall.driver1.init))
		KEEP(*(.initcall.driver2.init))
		KEEP(*(.initcall.driver3.init))
		KEEP(*(.initcall.driver4.init))

		KEEP(*(.initcall.driverlate0.init))
		KEEP(*(.initcall.driverlate1.init))
		KEEP(*(.initcall.driverlate2.init))
		KEEP(*(.initcall.driverlate3.init))
		KEEP(*(.initcall.driverlate4.init))

		KEEP(*(.initcall.fs0.init))
		KEEP(*(.initcall.fs1.init))
		KEEP(*(.initcall.fs2.init))
		KEEP(*(.initcall.fs3.init))
		KEEP(*(.initcall.fs4.init))

		KEEP(*(.initcall.rootfs0.init))
		KEEP(*(.initcall.rootfs1.init))
		KEEP(*(.initcall.rootfs2.init))
		KEEP(*(.initcall.rootfs3.init))
		KEEP(*(.initcall.rootfs4.init))

		KEEP(*(.initcall.others0.init))
		KEEP(*(.initcall.others1.init))
		KEEP(*(.initcall.others2.init))
		KEEP(*(.initcall.others3.init))
		KEEP(*(.initcall.others4.init))
    }

    . = ALIGN(8);
    __kconsoleinit  0 : {
		KEEP(*(.console.cmd))
    }

    . = ALIGN(8);
    __kadec         0 : {
		KEEP(*(.padec.plugin))
    }

    __kvdec         0 : {
		KEEP(*(.pvdec.plugin))
    }

    . = ALIGN(8);
    /* C++ static constructors (.init_array)
     * SORT ensures proper ordering by priority (init_array.00000, init_array.00001, etc.)
     * KEEP ensures these sections are not discarded during linking
     */
    .init_array     0 : {
		KEEP(*(SORT(.init_array.*)))
		KEEP(*(.init_array))
    }

    . = ALIGN(8);
    /* C++ static destructors (.fini_array)
     * SORT ensures proper ordering by priority (fini_array.00000, fini_array.00001, etc.)
     * KEEP ensures these sections are not discarded during linking
     * Note: Destructors are called in reverse order at runtime
     */
    .fini_array     0 : {
		KEEP(*(SORT(.fini_array.*)))
		KEEP(*(.fini_array))
    }

    __jump_table        0 : ALIGN(8) { KEEP(*(__jump_table)) }
}      
