# 随包工具版本

本源码目录当前用于 Windows x64 开发验证的工具：

| 工具 | 版本/构建 | 来源 |
|---|---|---|
| yt-dlp | 2026.11.23 | https://github.com/yt-dlp/yt-dlp/releases |
| FFmpeg / FFprobe | 9.1 essentials_build-www.gyan.dev | https://www.gyan.dev/ffmpeg/builds/ |

版本通过本地 `yt-dlp.exe --version` 和 `ffmpeg.exe -version` 读取。FFmpeg 构建参数包含 `--enable-gpl --enable-version3`，发布时必须按实际二进制履行 GPL 及相关组件的许可证义务。

运行时不自动下载或更新这些工具。升级后应重新执行单元测试及 MP4、M3U8、中文路径、取消和超时回归测试。
