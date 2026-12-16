@echo off
chcp 65001 >nul
setlocal enabledelayedexpansion

echo ============================================
echo   OpenSSL AES-128-CBC 批量加密（仅加密）
echo ============================================
echo.

:: ===== 输入密钥与路径 =====
set /p KEY=请输入16字节(32位HEX)加密密钥(例如 00112233445566778899aabbccddeeff):
set /p IV=请输入16字节(32位HEX)加密IV(例如 00000000000000000000000000000000):
set /p TARGET_PATH=请输入需要加密的文件夹路径(例如 当前目录:. ):

if not exist "%TARGET_PATH%" (
    echo [错误] 路径不存在:"%TARGET_PATH%"
    pause
    exit /b
)

:: ===== 输出与日志 =====
set "OUTPUT_DIR=%TARGET_PATH%\encrypted"
if not exist "%OUTPUT_DIR%" mkdir "%OUTPUT_DIR%"
set "LOG_FILE=%OUTPUT_DIR%\failed_files.txt"
> "%LOG_FILE%" echo 失败文件列表:

echo.
echo 使用的加密参数:
echo   Key = "%KEY%"
echo   IV  = "%IV%"
echo   输出目录 = "%OUTPUT_DIR%"
echo.

:: ===== 批量遍历 =====
for %%F in ("%TARGET_PATH%\*.*") do (
    if not exist "%%~fF\" (
        set "FILE=%%~fF"
        set "NAME=%%~nF"
        set "EXT=%%~xF"
        set "IS_MEDIA=0"

        :: 仅允许常见媒体扩展（可按需增减）
        for %%E in (.ts .mp4 .m4v .avi .mkv .mov .mpeg .mpg .DAT .3gp .flv .m2ts .rm .rmvb .vob .webm .wmv .mjpeg .trp) do (
            if /i "!EXT!"=="%%E" set "IS_MEDIA=1"
        )

        if !IS_MEDIA! == 1 (
            echo -----------------------------------------------------
            echo 加密中:"!FILE!"
            openssl.exe enc -aes-128-cbc -in "!FILE!" -out "%OUTPUT_DIR%\!NAME!.hcenc!EXT!" -K %KEY% -iv %IV%
            if not exist "%OUTPUT_DIR%\!NAME!.hcenc!EXT!" (
                echo !FILE! >> "%LOG_FILE%"
                echo [加密失败] 未生成输出文件
            ) else (
                for %%Z in ("%OUTPUT_DIR%\!NAME!.hcenc!EXT!") do if %%~zZ==0 (
                    echo !FILE! >> "%LOG_FILE%"
                    echo [加密失败] 输出文件大小为0
                ) else (
                    echo [加密完成] "%OUTPUT_DIR%\!NAME!.hcenc!EXT!"
                )
            )
        )
    )
)

echo.
echo ============================================
echo 加密操作已完成
echo output path: "%OUTPUT_DIR%"
echo failed file: "%LOG_FILE%"
echo ============================================
pause
exit /b