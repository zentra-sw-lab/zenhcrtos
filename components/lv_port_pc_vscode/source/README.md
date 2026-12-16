# 更新子模块
```powershell
git submodule update --init --recursive
```

# 安装CMake
双击install目录下的cmake-3.31.0-rc2-windows-x86_64.msi进行安装，根据默认选项安装即可

# 安装CMake Tools、C/C++ Extension Pack插件

点击vscode左侧的拓展图标，搜索Cmake Tools插件进行安装，同理安装C/C++ Extension Pack插件

<img src=".\resources\setup_CmakeTools.png" style="zoom:75%;" />

# 部署Mingw32工具链

在项目目录下终端输入：

```powershell
.\deploy_mingw.bat
```

命令结束后会在项目里面生成Mingw32工具链文件夹

# cmake配置设置

1. 点击cmake工具图标进行选择配置

   <img src=".\resources\use_process1.png" style="zoom:75%;" />

2. 点击下面工具栏的齿轮进行生成，等待生成完毕后点击虫子的标志进行项目调试

   <img src=".\resources\use_process2.png" style="zoom:75%;" />

3. 进行断点调试

   ![](.\resources\debug.png)