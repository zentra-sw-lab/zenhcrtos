#!/bin/bash
### ===================================================================
### 脚本名称：stack_parser.sh
### 功能描述：解析线程调用栈并生成符号化报告
### 使用方法：./stack_parser.sh	<OUT文件> <输入文件> <输出文件>
###   <OUT文件>    包含调试信息的可执行文件路径(projector.out)
###   <输入文件>   原始调用栈数据文件, 平台串口命令：dumpstack all或者 dumpstack <stack addr>(如0x8179e000), 复制到输出文件stack.txt
###                 的输出文本文件
###   <输出文件>   生成的符号化报告路径
### 示例：
###   ./stack_parser.sh projector.out stack.txt report.txt
### ===================================================================

# 参数校验与帮助信息
help() { sed -rn 's/^### ?//;T;p;' "$0"; }
[[ $# -ne 3 ]] && { 
    echo -e "\033[31m参数错误：需3个参数[OUT文件 输入文件 输出文件]\033[0m" >&2
    help >&2
    exit 1
}
out_file="$1" input_file="$2" output_file="$3"
[[ -f "$out_file" ]] || { echo -e "\033[31mOUT文件不存在: $out_file\033[0m" >&2; exit 2; }
[[ -f "$input_file" ]] || { echo -e "\033[31m输入文件不存在: $input_file\033[0m" >&2; exit 3; }

# ------------------------- 核心解析引擎 -------------------------
parse_stack() {
    # 调试输出参数
    echo "=== 调试信息 ===" >&2
    echo "输入文件首行: $(head -1 "$input_file")" >&2

    # 第一阶段：顺序记录线程数据, 收集线程信息（增强正则匹配）
    declare -a thread_headers addresses_list
    current_header=""
    while IFS= read -r line || [[ -n "$line" ]]; do
        # 增强线程头匹配
        if [[ "$line" =~ [Tt]ask[[:space:]]*stack.*(0x[0-9a-f]+) ]]; then
            [[ -n "$current_header" ]] && thread_headers+=("$current_header")
            current_header="$line"
            addresses_list+=("")
            echo "匹配到线程头: $line" >&2
        # 增强地址提取
        elif [[ "$line" =~ ra[[:space:]]+(0x[0-9a-fA-F]{8,}) ]]; then
            last_idx=$(( ${#addresses_list[@]} - 1 ))
            [[ $last_idx -ge 0 ]] && {
                addresses_list[$last_idx]+="${BASH_REMATCH[1]} "
                echo "捕获地址: ${BASH_REMATCH[1]}" >&2
            }
        fi
    done < "$input_file"
    [[ -n "$current_header" ]] && thread_headers+=("$current_header")

    # 调试输出中间结果
    echo "=== 解析结果 ===" >&2
    echo "线程头数量: ${#thread_headers[@]}" >&2
    echo "地址列表数量: ${#addresses_list[@]}" >&2

    # 第二阶段：生成符号化报告
    (
        echo "系统调用栈分析报告 - 生成时间: $(date '+%Y-%m-%d %H:%M:%S')"
        echo "=============================================="
        echo "可执行文件: $(realpath "$out_file")"
        echo "输入文件: $(realpath "$input_file")"
        echo

        for ((idx=0; idx<${#thread_headers[@]}; idx++)); do
            # 提取栈地址
            current_header="${thread_headers[$idx]}"
            if [[ "$current_header" =~ 0x([0-9a-fA-F]{8,}) ]]; then
                stack_addr="${BASH_REMATCH[0]}"
            else
                stack_addr="unknown_address"
            fi

            addresses="${addresses_list[$idx]}"
            [[ -z "$addresses" ]] && {
                echo "线程 $((idx+1)) 无有效地址" >&2
                continue
            }

            # 地址有效性校验
            valid_addrs=()
            for addr in $addresses; do
                [[ "$addr" =~ ^0x[0-9a-fA-F]{8,}$ ]] && valid_addrs+=("$addr")
            done
            [[ ${#valid_addrs[@]} -eq 0 ]] && {
                echo "线程 $((idx+1)) 地址无效" >&2
                continue
            }

            # 符号解析
            echo "解析地址: ${valid_addrs[*]}" >&2
            symbol_info=$(addr2line -e "$out_file" -f -C ${valid_addrs[@]} 2>symbol_errors.log)
            [[ $? -ne 0 ]] && {
                echo -e "\033[33m符号解析错误，详见symbol_errors.log\033[0m" >&2
            }

            # 处理解析结果
            declare -a funcs=() locations=()
            mapfile -t lines <<< "$symbol_info"
            for ((i=0; i<${#lines[@]}; i+=2)); do
                funcs+=("${lines[i]%% at*}")
                locations+=("${lines[i+1]:-??:0}")
            done

            # 格式化输出
            echo "线程 $((idx+1)) 调用栈($stack_addr):"
            echo "-------------------------"
            for ((i=0; i<${#funcs[@]}; i++)); do
                printf "%-18s %-45.45s %s\n" \
                    "[${valid_addrs[$i]}]" \
                    "${funcs[$i]:-未知函数}" \
                    "${locations[$i]}"
            done
            echo
        done
    ) > "$output_file"
}

# 执行解析
if ! parse_stack; then
    echo -e "\033[31m解析失败，请检查输入文件格式或OUT文件调试信息\033[0m" >&2
    exit 4
fi

echo -e "\033[32m分析完成！报告路径: $(realpath "$output_file")\033[0m"