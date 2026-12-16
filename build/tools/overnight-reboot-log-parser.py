import re
import sys
import os
import argparse
from datetime import datetime
import csv

def parse_timestamp(timestamp_str):
    """将时间戳字符串解析为datetime对象"""
    return datetime.strptime(timestamp_str, "[%m-%d-%H:%M:%S.%f]")

def calculate_time_diff(current, previous):
    """计算两个datetime对象之间的毫秒差"""
    if previous is None:
        return 0
    delta = current - previous
    return int(delta.total_seconds() * 1000)

def get_output_filename(input_file):
    """根据输入文件名生成输出文件名"""
    base, _ = os.path.splitext(input_file)
    return f"{base}.csv"

def process_log_file(input_file, output_file, max_interval, pattern):
    """处理日志文件并生成CSV结果"""
    regex_pattern = r'^(\[[^\]]+\])(' + re.escape(pattern) + r')'
    pattern_compiled = re.compile(regex_pattern)
    previous_time = None
    results = []
    exceed_count = 0
    
    with open(input_file, 'r') as f:
        for line in f:
            match = pattern_compiled.search(line.strip())
            if match:
                timestamp_str = match.group(1)
                boot_str = match.group(2)
                current_time = parse_timestamp(timestamp_str)
                time_diff = calculate_time_diff(current_time, previous_time)
                exceeds = 1 if time_diff > max_interval else 0
                exceed_count += exceeds
                results.append([timestamp_str, boot_str, time_diff, max_interval, exceeds])
                previous_time = current_time
    
    # 添加汇总行
    if results:
        results.append(["", "", "", "Total exceeds:", exceed_count])
    
    # 写入CSV文件
    with open(output_file, 'w', newline='') as csvfile:
        writer = csv.writer(csvfile)
        writer.writerow(['Timestamp', 'Boot String', 'Time Difference (ms)', 'Max Interval', 'Exceeds Threshold'])
        writer.writerows(results)

def main():
    parser = argparse.ArgumentParser(description='分析日志文件中的时间间隔')
    parser.add_argument('input_file', help='输入的日志文件路径')
    parser.add_argument('max_interval', type=int, help='最大允许的时间间隔(毫秒)')
    parser.add_argument('--pattern', default="time to boot:", 
                      help='要匹配的字符串模式(默认:"time to boot:")')
    args = parser.parse_args()
    
    if not os.path.exists(args.input_file):
        print(f"错误：输入文件 {args.input_file} 不存在")
        sys.exit(1)
        
    output_file = get_output_filename(args.input_file)
    process_log_file(args.input_file, output_file, args.max_interval, args.pattern)
    print(f"分析完成，结果已保存到 {output_file}")

if __name__ == "__main__":
    main()