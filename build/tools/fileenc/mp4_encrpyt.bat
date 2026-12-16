@echo off

set /p key=请输入加密的key:
echo 加密key: %key%
set /p enc_dir=请输入要加密的目录:
echo 加密路径: %enc_dir%
rd /s /Q %enc_dir%\encrypted
md %enc_dir%\encrypted

for %%a in (%enc_dir%\*.mp4 %enc_dir%\*.avi %enc_dir%\*.flv %enc_dir%\*.ts %enc_dir%\*.mkv %enc_dir%\*.mov %enc_dir%\*.mpeg %enc_dir%\*.mpg %enc_dir%\*.DAT %enc_dir%\*.3gp %enc_dir%\*.flv %enc_dir%\*.m2ts %enc_dir%\*.rm %enc_dir%\*.rmvb %enc_dir%\*.vob %enc_dir%\*.webm %enc_dir%\*.wmv %enc_dir%\*.mjpeg %enc_dir%\*.trp) do (
    echo 开始加密 %%~nxa
    cmd /c ffmpeg.exe -i "%%a" -vcodec copy -acodec copy -encryption_scheme cenc-aes-ctr -encryption_key %key% -encryption_kid a7e61c373e219033c21091fa607bf3b8 "%enc_dir%\encrypted\%%~na.enc.mp4"
    echo 加密 %%~nxa 完成
)

echo 加密完成

pause