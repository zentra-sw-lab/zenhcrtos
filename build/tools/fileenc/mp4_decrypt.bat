@echo off

set /p key=请输入加密的key:
echo 加密key: %key%
set /p enc_dir=请输入要播放的文件:
echo 播放路径: %enc_dir%

ffplay.exe -i "%enc_dir%" -decryption_key %key%

pause