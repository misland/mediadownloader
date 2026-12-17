# 外部工具

开发计划建议的可选工具暂存目录。当前 Windows 构建直接读取源码根目录中的 `yt-dlp.exe`、`ffmpeg.exe`、`ffprobe.exe`，并在构建后复制到程序输出目录。

这些二进制体积较大，不随仓库提交，请按需下载后放到源码根目录：

| 工具 | 开发时使用的版本 | 获取 |
| --- | --- | --- |
| yt-dlp | 2026.11.23 | https://github.com/yt-dlp/yt-dlp/releases |
| FFmpeg / FFprobe | 9.1 essentials build | https://www.gyan.dev/ffmpeg/builds/ |

不要把不同操作系统或 CPU 架构的二进制混入同一个发布包。
