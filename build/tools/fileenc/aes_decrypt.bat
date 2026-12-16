@echo off
chcp 65001 >nul
setlocal enabledelayedexpansion

echo ============================================
echo   OpenSSL AES-128-CBC 批量解密
echo ============================================
echo.

:: ===== 输入 =====
set /p KEY=请输入16字节(32位HEX)解密密钥(例如 00112233445566778899aabbccddeeff):
set /p IV=请输入16字节(32位HEX)解密IV(例如 00000000000000000000000000000000):
set /p ENCRYPTED_DIR=请输入 encrypted 文件夹路径:

if not exist "%ENCRYPTED_DIR%" (
    echo [错误] encrypted 路径不存在
    pause
    exit /b
)

:: ===== 计算同级目录 =====
for %%D in ("%ENCRYPTED_DIR%") do set "BASE_DIR=%%~dpD"
set "DECRYPTED_DIR=%BASE_DIR%decrypted"

if not exist "%DECRYPTED_DIR%" mkdir "%DECRYPTED_DIR%"

set "LOG_FILE=%DECRYPTED_DIR%\failed_files.txt"
> "%LOG_FILE%" echo 解密失败文件列表:

echo.
echo 解密参数:
echo   Key = %KEY%
echo   IV  = %IV%
echo   输入目录 = %ENCRYPTED_DIR%
echo   输出目录 = %DECRYPTED_DIR%
echo.

:: ===== 开始解密 =====
for %%F in ("%ENCRYPTED_DIR%\*.hcenc*") do (
    set "FILE=%%~fF"
    set "NAME=%%~nF"
    set "EXT=%%~xF"

    :: 去掉 .hcenc
    set "ORIGINAL_NAME=!NAME:.hcenc=!"

    echo -----------------------------------------------------
    echo 解密: "!FILE!"

    openssl.exe enc -d -aes-128-cbc ^
        -in "!FILE!" ^
        -out "%DECRYPTED_DIR%\!ORIGINAL_NAME!!EXT!" ^
        -K %KEY% -iv %IV%

    if not exist "%DECRYPTED_DIR%\!ORIGINAL_NAME!!EXT!" (
        echo !FILE! >> "%LOG_FILE%"
        echo [失败] 未生成文件
    ) else (
        for %%Z in ("%DECRYPTED_DIR%\!ORIGINAL_NAME!!EXT!") do if %%~zZ==0 (
            echo !FILE! >> "%LOG_FILE%"
            echo [失败] 输出文件为0字节
        ) else (
            echo [成功] "!ORIGINAL_NAME!!EXT!"
        )
    )
)

echo.
echo ============================================
echo 解密完成
echo decrypted 目录: "%DECRYPTED_DIR%"
echo 失败记录: "%LOG_FILE%"
echo ============================================
pause
exit /b
