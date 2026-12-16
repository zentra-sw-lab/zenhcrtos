#!/bin/bash

# Script: strip-debug.sh
# Function: Strip debug information from all .a static library files using --strip-debug
#           Ensures that repeated execution won't change binary content if files haven't been updated
# Tool path: /opt/mips32-mti-elf/2019.09-03-2/bin/mips-mti-elf-strip

set -euo pipefail

# Configuration
STRIP_TOOL="/opt/mips32-mti-elf/2019.09-03-2/bin/mips-mti-elf-strip"
READELF_TOOL="/opt/mips32-mti-elf/2019.09-03-2/bin/mips-mti-elf-readelf"
PROJECT_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
STATE_FILE="${PROJECT_ROOT}/.strip_debug_state"

# Check if strip tool exists
if [ ! -f "${STRIP_TOOL}" ]; then
    echo "Error: strip tool not found: ${STRIP_TOOL}" >&2
    exit 1
fi

if [ ! -x "${STRIP_TOOL}" ]; then
    echo "Error: strip tool is not executable: ${STRIP_TOOL}" >&2
    exit 1
fi

# Check if readelf tool exists
if [ ! -f "${READELF_TOOL}" ]; then
    echo "Error: readelf tool not found: ${READELF_TOOL}" >&2
    exit 1
fi

if [ ! -x "${READELF_TOOL}" ]; then
    echo "Error: readelf tool is not executable: ${READELF_TOOL}" >&2
    exit 1
fi

# Helper function: convert absolute path to relative path (relative to PROJECT_ROOT)
to_relative_path() {
    local abs_path="$1"
    # Use realpath to normalize paths, then use sed to remove PROJECT_ROOT prefix
    local rel_path
    rel_path=$(echo "${abs_path}" | sed "s|^${PROJECT_ROOT}/||")
    if [ "${rel_path}" = "${abs_path}" ]; then
        # If sed didn't replace anything, path is not under PROJECT_ROOT
        # Return original path (shouldn't happen, but handle it)
        echo "${abs_path}"
    else
        echo "${rel_path}"
    fi
}

# Helper function: convert relative path to absolute path
to_absolute_path() {
    local rel_path="$1"
    if [ -z "${rel_path}" ]; then
        return 1
    fi
    # If path starts with /, it's already absolute, return as is
    if [ "${rel_path#/}" != "${rel_path}" ]; then
        echo "${rel_path}"
    else
        echo "${PROJECT_ROOT}/${rel_path}"
    fi
}

# Read state file: format is "relative_file_path|original_hash|original_size|stripped_size"
# Use original hash to check if file has been updated, use readelf to check debug sections to determine if already stripped
# Store using relative paths for portability
declare -A file_original_hash
declare -A file_original_size
declare -A file_stripped_size

if [ -f "${STATE_FILE}" ]; then
    while IFS='|' read -r file_path original_hash orig_size stripped_size; do
        # Convert absolute path to relative path if needed (for backward compatibility)
        rel_path=""
        if [ "${file_path#/}" != "${file_path}" ]; then
            # Absolute path, convert to relative
            rel_path=$(to_relative_path "${file_path}")
        else
            # Already relative path
            rel_path="${file_path}"
        fi
        
        # Skip empty lines or invalid entries
        if [ -z "${rel_path}" ] || [ -z "${original_hash}" ]; then
            continue
        fi
        
        file_original_hash["${rel_path}"]="${original_hash}"
        file_original_size["${rel_path}"]="${orig_size}"
        file_stripped_size["${rel_path}"]="${stripped_size}"
    done < "${STATE_FILE}"
fi

# Check if file contains debug sections
# Returns 0 if contains debug sections (not stripped), returns 1 if not (already stripped)
check_has_debug_sections() {
    local file_path="$1"
    local result
    
    # Use readelf -S to list all sections, check if contains sections starting with .debug
    # .mdebug.abi32 is special, not considered a debug section (usually won't be stripped)
    # .rel.debug_* are relocation sections, not considered debug sections
    # We only check real .debug_* sections (like .debug_info, .debug_line, etc.)
    result=$("${READELF_TOOL}" -S "${file_path}" 2>/dev/null | \
             awk '/\[.*\]/ && /\.debug/ && !/\.rel\.debug/ && !/\.mdebug/ {found=1; exit} END {exit !found}')
    
    return $result
}

# Temporary state file
TEMP_STATE_FILE="${STATE_FILE}.tmp"
> "${TEMP_STATE_FILE}"

# Statistics variables (global variables for statistics)
PROCESSED_COUNT=0
SKIPPED_COUNT=0
FAILED_COUNT=0

# Process a single file
process_file() {
    local file_path="$1"
    local result=""
    
    # Convert absolute path to relative path for state file operations
    local rel_path
    rel_path=$(to_relative_path "${file_path}")
    
    # Skip symbolic links
    if [ -L "${file_path}" ]; then
        echo "Skipping symbolic link: ${file_path}"
        SKIPPED_COUNT=$((SKIPPED_COUNT + 1))
        return 0
    fi
    
    # Check if file exists and is readable
    if [ ! -f "${file_path}" ] || [ ! -r "${file_path}" ]; then
        echo "Warning: file does not exist or is not readable: ${file_path}" >&2
        FAILED_COUNT=$((FAILED_COUNT + 1))
        return 1
    fi
    
    # Get current file size
    local current_size
    current_size=$(stat -c%s "${file_path}" 2>/dev/null || stat -f%z "${file_path}" 2>/dev/null)
    
    # Calculate current file hash (used to check if original file has been updated)
    local current_hash
    current_hash=$(md5sum < "${file_path}" | cut -d' ' -f1)
    
    # Check if file has already been stripped by trying to strip a temporary copy
    # This is more reliable than using readelf, as it directly tests if stripping would change the file
    local temp_test
    temp_test=$(mktemp)
    cp "${file_path}" "${temp_test}"
    local test_size_before
    test_size_before=$(stat -c%s "${temp_test}" 2>/dev/null || stat -f%z "${temp_test}" 2>/dev/null)
    
    local is_already_stripped=false
    local test_size_after="${test_size_before}"
    
    if "${STRIP_TOOL}" --strip-debug "${temp_test}" 2>/dev/null; then
        test_size_after=$(stat -c%s "${temp_test}" 2>/dev/null || stat -f%z "${temp_test}" 2>/dev/null)
        
        # If size before and after strip is the same, file has already been stripped
        if [ "${test_size_before}" == "${test_size_after}" ]; then
            is_already_stripped=true
        fi
    fi
    rm -f "${temp_test}"
    
    # If file has already been stripped, check if we should skip based on state
    # Use relative path as key for state lookup
    if [ "$is_already_stripped" = true ]; then
        # Check if original file has been updated
        # If original hash matches current hash, and size matches stripped size, skip
        if [ -n "${file_original_hash["${rel_path}"]:-}" ] && \
           [ -n "${file_stripped_size["${rel_path}"]:-}" ] && \
           [ "${current_hash}" == "${file_original_hash["${rel_path}"]}" ] && \
           [ "${current_size}" == "${file_stripped_size["${rel_path}"]}" ]; then
            # Original file hasn't changed, and file has been stripped with matching size
            echo "Skipping (already stripped, original unchanged): ${file_path}"
            echo "${rel_path}|${file_original_hash["${rel_path}"]}|${file_original_size["${rel_path}"]}|${file_stripped_size["${rel_path}"]}" >> "${TEMP_STATE_FILE}"
            SKIPPED_COUNT=$((SKIPPED_COUNT + 1))
            return 0
        else
            # File has been stripped (size didn't change), but state may be outdated
            # Update state and skip
            echo "Skipping (already stripped): ${file_path}"
            echo "${rel_path}|${current_hash}|${current_size}|${test_size_after}" >> "${TEMP_STATE_FILE}"
            SKIPPED_COUNT=$((SKIPPED_COUNT + 1))
            return 0
        fi
    fi
    
    # File needs to be stripped: either it contains debug sections, or state indicates it needs processing
    echo "Processing: ${file_path}"
    
    # Save file size and hash before strip (as "original" values)
    local original_size="${current_size}"
    local temp_for_original_hash
    temp_for_original_hash=$(mktemp)
    cp "${file_path}" "${temp_for_original_hash}"
    local original_hash
    original_hash=$(md5sum < "${temp_for_original_hash}" | cut -d' ' -f1)
    rm -f "${temp_for_original_hash}"
    
    # Process in temporary file
    local temp_file
    temp_file=$(mktemp)
    cp "${file_path}" "${temp_file}"
    
    local temp_size_before
    temp_size_before=$(stat -c%s "${temp_file}" 2>/dev/null || stat -f%z "${temp_file}" 2>/dev/null)
    
    # Execute strip
    if ! "${STRIP_TOOL}" --strip-debug "${temp_file}" 2>/dev/null; then
        echo "Warning: strip failed: ${file_path}" >&2
        rm -f "${temp_file}"
        FAILED_COUNT=$((FAILED_COUNT + 1))
        return 1
    fi
    
    local temp_size_after
    temp_size_after=$(stat -c%s "${temp_file}" 2>/dev/null || stat -f%z "${temp_file}" 2>/dev/null)
    
    # If size before and after strip is the same, file doesn't contain debug information
    if [ "${temp_size_before}" == "${temp_size_after}" ]; then
        echo "  -> File does not contain debug information, unchanged"
        rm -f "${temp_file}"
        # Record state (original and stripped sizes are the same) using relative path
        echo "${rel_path}|${original_hash}|${original_size}|${original_size}" >> "${TEMP_STATE_FILE}"
        SKIPPED_COUNT=$((SKIPPED_COUNT + 1))
        return 0
    fi
    
    # Replace original file (using atomic operation for safety)
    # First backup original file info for restoring timestamp
    local original_mtime
    original_mtime=$(stat -c %Y "${file_path}" 2>/dev/null || stat -f %m "${file_path}" 2>/dev/null)
    
    # Replace file
    if ! mv "${temp_file}" "${file_path}"; then
        echo "Error: cannot replace file: ${file_path}" >&2
        rm -f "${temp_file}"
        FAILED_COUNT=$((FAILED_COUNT + 1))
        return 1
    fi
    
    # Restore original modification time (if need to maintain timestamp consistency)
    touch -d "@${original_mtime}" "${file_path}" 2>/dev/null || touch -t "$(date -r "${original_mtime}" +%Y%m%d%H%M.%S)" "${file_path}" 2>/dev/null || true
    
    # Calculate final file size
    local final_size
    final_size=$(stat -c%s "${file_path}" 2>/dev/null || stat -f%z "${file_path}" 2>/dev/null)
    
    echo "  -> Done, original size: ${original_size} bytes, processed size: ${final_size} bytes"
    
    # Record state: save original hash, original size and stripped size using relative path
    echo "${rel_path}|${original_hash}|${original_size}|${final_size}" >> "${TEMP_STATE_FILE}"
    
    PROCESSED_COUNT=$((PROCESSED_COUNT + 1))
    return 0
}

# Find all .a files and process them
echo "Starting to scan .a files..."
echo "Project root: ${PROJECT_ROOT}"
echo "strip tool: ${STRIP_TOOL}"
echo "readelf tool: ${READELF_TOOL}"
echo ""

# Use find to locate all .a files (excluding symbolic links)
while IFS= read -r -d '' file_path; do
    process_file "${file_path}" || true
done < <(find "${PROJECT_ROOT}" -type f -name "*.a" -print0 2>/dev/null)

# Replace state file
if [ -f "${TEMP_STATE_FILE}" ]; then
    # Clean up records for files that no longer exist
    # Note: file_path in state file is now relative path
    cleaned_state=$(mktemp)
    while IFS='|' read -r file_path original_hash orig_size stripped_size; do
        # Convert relative path to absolute path to check if file exists
        abs_path=$(to_absolute_path "${file_path}")
        if [ -f "${abs_path}" ]; then
            echo "${file_path}|${original_hash}|${orig_size}|${stripped_size}" >> "${cleaned_state}"
        fi
    done < "${TEMP_STATE_FILE}"
    
    # Sort by file path to ensure consistency
    sort -u "${cleaned_state}" > "${TEMP_STATE_FILE}"
    mv "${TEMP_STATE_FILE}" "${STATE_FILE}"
    rm -f "${cleaned_state}"
    
    echo ""
    echo "State updated: ${STATE_FILE}"
fi

echo ""
echo "Processing completed!"
echo "  - Processed: ${PROCESSED_COUNT} files"
echo "  - Skipped: ${SKIPPED_COUNT} files"
echo "  - Failed: ${FAILED_COUNT} files"

exit 0
