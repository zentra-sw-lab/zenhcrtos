#!/bin/bash

usage() {
    cat << EOF
	
用法: $0 <调用栈文件> <根目录> [优先文件1 优先文件2 ... 优先文件32]

说明:
  <调用栈文件>   包含地址和库路径的调用栈文本文件，应用崩溃时的输出信息保存为文本文件，文本内容如下：
			=== Stack frame stack (PID: 1137, Buffer size: 1024) ===
			[00](1)  0x00406ec4(0x00006ec4)    /usr/bin/hstudioapp-projector
			[01](5)  0x00406ec4(0x00006ec4)    /usr/bin/hstudioapp-projector
			[02](9)  0x00405d3c(0x00005d3c)    /usr/bin/hstudioapp-projector
			[03](11)  0x00406e38(0x00006e38)    /usr/bin/hstudioapp-projector
			[04](13)  0x00406e30(0x00006e30)    /usr/bin/hstudioapp-projector
			[05](18)  0x77470890(0x00014890)    /usr/lib/liblvgl.so
			[06](23)  0x004046d4(0x000046d4)    /usr/bin/hstudioapp-projector
			......

  <根目录>       目标文件系统的根目录，一般为编译目录下的staging目录，这里的文件一般有debug信息
  [优先文件]     可选的带调试信息的文件路径，将优先于根目录下的文件使用

示例:
  $0 stack.txt staging
  $0 stack.txt staging build/hstudioapp-projector-custom/hstudioapp-projector

输出格式:
  D-Debug   [帧号](调用次数)  主地址(偏移地址)  函数信息  库路径
  R-Release [帧号](调用次数)  主地址(偏移地址)  函数信息  库路径

标识说明:
  D-Debug   使用优先文件（带调试信息）解析的结果
  R-Release 使用根目录文件（可能无调试信息）解析的结果
  
EOF
    exit 1
}

#ADDR2=addr2line
ADDR2=host/bin/mips-mti-linux-gnu-addr2line

if [ $# -lt 2 ] || [ $# -gt 34 ]; then
    echo "错误: 参数数量不正确 (需要 2-34 个)" >&2
    usage
fi

STACK_FILE="$1"
ROOT_DIR="$2"
shift 2

priority_files=()
for file in "$@"; do
    if [ ${#priority_files[@]} -lt 32 ]; then
        priority_files+=("$file")
    else
        echo "警告: 超过32个优先文件限制，忽略: $file" >&2
    fi
done

if [ ! -f "$STACK_FILE" ]; then
    echo "错误: 调用栈文件 '$STACK_FILE' 不存在" >&2
    exit 1
fi

if [ ! -d "$ROOT_DIR" ]; then
    echo "错误: 根目录 '$ROOT_DIR' 不存在" >&2
    exit 1
fi

if ! command -v $ADDR2 &> /dev/null; then
    echo "错误: $ADDR2 命令未找到" >&2
    exit 1
fi

declare -A priority_map
for file_path in "${priority_files[@]}"; do
    if [ -f "$file_path" ]; then
        file_base=$(basename "$file_path")
        priority_map["$file_base"]="$file_path"
    fi
done

process_stack_file() {
    local stack_file="$1"
    local root_dir="$2"
    local frame_count=0
    local success_count=0
    local priority_used_count=0
    
    # 修复后的正则表达式 - 关键修改！
    # 匹配格式: [00](1)  0x00406ec4(0x00006ec4)    /usr/bin/hstudioapp-projector
    local pattern='^[[:space:]]*\[([0-9]+)\]\(([0-9]+)\)[[:space:]]+([0-9a-fx]+)\(([0-9a-fx]+)\)[[:space:]]+([^[:space:]]+)[[:space:]]*$'
    
    echo "开始解析调用栈文件: $stack_file"
    echo "根目录: $root_dir"
    echo "优先文件数量: ${#priority_files[@]}"
    echo ""
    
    while IFS= read -r line; do
        [[ -z "$line" ]] && continue
        [[ "$line" =~ ^=== ]] && continue
        [[ "$line" =~ ^wait ]] && continue
        [[ "$line" =~ \[vdso\] ]] && continue
        
        # 调试输出原始行（可选）
        # echo "调试: 处理行: $line" >&2
        
        if [[ "$line" =~ $pattern ]]; then
            frame_num="${BASH_REMATCH[1]}"
            call_count="${BASH_REMATCH[2]}"
            main_addr="${BASH_REMATCH[3]}"
            offset_addr="${BASH_REMATCH[4]}"
            lib_path="${BASH_REMATCH[5]}"
            
            ((frame_count++))
            
            # 调试输出匹配结果（可选）
            # echo "调试: 匹配成功 - 帧号:$frame_num, 主地址:$main_addr, 库路径:$lib_path" >&2
            
            if [[ "$main_addr" =~ ^0x004 ]]; then
                use_addr="$main_addr"
            else
                use_addr="$offset_addr"
            fi
            
            lib_basename=$(basename "$lib_path")
            full_path=""
            source_type=""
            
            if [[ -v priority_map["$lib_basename"] ]] && [ -f "${priority_map["$lib_basename"]}" ]; then
                full_path="${priority_map["$lib_basename"]}"
                source_type="D"
                ((priority_used_count++))
            else
                full_path="${root_dir}${lib_path}"
                source_type="R"
            fi
            
            if [ ! -f "$full_path" ]; then
                continue
            fi
            
            func_info=$($ADDR2 -e "$full_path" "$use_addr" -f -C -p 2>/dev/null)
            
            ((success_count++))
            echo "$source_type [$frame_num]($call_count)  $main_addr($offset_addr)  $func_info  $full_path"
        else
            echo "无法解析行: $line" >&2
        fi
    done < "$stack_file"
    
    echo ""
    echo "解析完成: 总帧数: $frame_count, 成功解析: $success_count, 使用优先文件: $priority_used_count"
}

process_stack_file "$STACK_FILE" "$ROOT_DIR"