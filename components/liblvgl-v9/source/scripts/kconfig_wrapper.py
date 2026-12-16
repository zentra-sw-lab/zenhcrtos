#!/usr/bin/env python3
"""
Wrapper script to use kconfiglib for Kconfig operations.
This replaces the old Kconfig tools that don't support 'imply' syntax.
"""

import sys
import os
import subprocess

def main():
    if len(sys.argv) < 2:
        print("Usage: kconfig_wrapper.py <command> [args...]")
        print("Commands: menuconfig, olddefconfig, silentoldconfig, oldconfig, etc.")
        sys.exit(1)
    
    command = sys.argv[1]
    kconfig_file = "Kconfig"
    
    # Find Kconfig file in current directory or parent
    if not os.path.exists(kconfig_file):
        # Try to find it
        for path in [".", "..", "../.."]:
            test_path = os.path.join(path, "Kconfig")
            if os.path.exists(test_path):
                kconfig_file = test_path
                break
    
    # Use kconfiglib's menuconfig command
    if command == "menuconfig":
        # Use the menuconfig command-line tool from kconfiglib
        # It should be in PATH after installing kconfiglib
        menuconfig_cmd = "menuconfig"
        
        # Change to directory containing Kconfig file
        kconfig_dir = os.path.dirname(os.path.abspath(kconfig_file)) or "."
        os.chdir(kconfig_dir)
        kconfig_file = os.path.basename(kconfig_file)
        
        # Execute menuconfig
        try:
            os.execvp(menuconfig_cmd, [menuconfig_cmd, kconfig_file])
        except FileNotFoundError:
            print("Error: menuconfig command not found.")
            print("Please install kconfiglib with menuconfig support:")
            print("  pip3 install 'kconfiglib[menuconfig]'")
            sys.exit(1)
    
    elif command in ["olddefconfig", "silentoldconfig", "oldconfig"]:
        from kconfiglib import Kconfig
        
        kconf = Kconfig(kconfig_file)
        if os.path.exists(".config"):
            kconf.load_config(".config")
        
        # Generate autoconf.h
        os.makedirs("include/generated", exist_ok=True)
        kconf.write_autoconf("include/generated/autoconf.h")
        
        # Update .config with defaults for new symbols
        kconf.write_config(".config")
    
    elif command == "alldefconfig":
        from kconfiglib import Kconfig
        
        kconf = Kconfig(kconfig_file)
        kconf.write_config(".config")
    
    else:
        print(f"Unknown command: {command}")
        print("Supported commands: menuconfig, olddefconfig, silentoldconfig, oldconfig, alldefconfig")
        sys.exit(1)

if __name__ == "__main__":
    main()

