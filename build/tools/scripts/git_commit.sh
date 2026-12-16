#!/bin/bash

#用途说明: 本脚本的作用是将当前sdk所有目录下所有未提交的代码，一次性提交到本地。
#使用场景: 再执行./build/tools/scripts/apply_patch.sh all打完所有补丁后，执行本脚本提交所有未提交的代码。
#使用方法：./build/tools/scripts/git_commit.sh <commit-message>
#
#eg: ./build/tools/scripts/git_commit.sh "0023-hcrtos-2026.04.y-Update-hsvc_2026060520"
#

CURRENT_DIR=$(cd "$(dirname "$0")/../../.." && pwd)
cd "$CURRENT_DIR"

source build/scripts/hrepo

function color_echo() {
    local color=$1
    shift
    echo -e "\033[${color}m$@\033[0m"
}

function show_usage() {
    echo "Usage: $0 <commit-message>"
    echo ""
    echo "将本地未提交的代码提交到本地仓库"
    echo ""
    echo "参数说明:"
    echo "  <commit-message>  提交信息（必填）"
    echo ""
    echo "示例:"
    echo "  $0 \"fix: update cast driver\""
    echo "  $0 \"feat: add HC17xx support\""
    echo ""
    echo "提交策略:"
    echo "  - 所有层级仓库: hrepo commit"
}

function commit_recursive() {
    local repo_path="$1"
    local msg="$2"

    #递归提交所有子模块, 包含嵌套子模块, 直到最底层子仓库
    for subpath in $(git -C "$repo_path" submodule status 2>/dev/null | awk '{print $2}'); do
        commit_recursive "$repo_path/$subpath" "$msg"
    done

    if [ -n "$(git -C "$repo_path" status --porcelain 2>/dev/null)" ]; then
        echo "正在提交: $repo_path"
        
        local original_dir=$(pwd)
        cd "$repo_path"
        
        git add -A
        
        if hrepo commit -m "$msg" 2>/dev/null; then
            color_echo "32" "  -> 使用 hrepo commit 提交成功"
        else
            color_echo "33" "  -> 无变更或已提交"
        fi
        
        cd "$original_dir"
        echo ""
    fi
}

function commit_all() {
    local msg="$1"

    echo "========================================"
    color_echo "36" "开始提交代码..."
    echo "========================================"
    echo ""

    echo "[1/3] 检查工作区状态..."
    echo ""
    hrepo status
    echo ""

    echo "[2/3] 递归提交所有子模块..."
    echo ""
    for subpath in $(git submodule status 2>/dev/null | awk '{print $2}'); do
        commit_recursive "$subpath" "$msg"
    done
    echo ""

    echo "[3/3] 提交主仓库（使用 hrepo commit）..."
    echo ""
    
    git add -A 2>/dev/null
    git add .gitmodules 2>/dev/null
    
    if ! git diff --cached --quiet 2>/dev/null; then
        if hrepo commit -m "$msg"; then
            echo ""
            echo "========================================"
            color_echo "32" "代码提交成功!"
            echo "========================================"
            echo ""
            color_echo "33" "在顶层目录执行 git log 可查看包含子模块信息的提交记录"
        else
            echo ""
            echo "========================================"
            color_echo "31" "主仓库提交失败，请手动检查"
            echo "========================================"
        fi
    else
        echo ""
        echo "========================================"
        color_echo "33" "主仓库无变更或已提交"
        echo "========================================"
    fi
}

if [ $# -eq 0 ]; then
    color_echo "31" "错误: 请提供提交信息"
    echo ""
    show_usage
    exit 1
fi

COMMIT_MSG="$1"

commit_all "$COMMIT_MSG"