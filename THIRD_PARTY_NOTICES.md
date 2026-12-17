# 第三方组件与源码说明

## yt-dlp 2026.11.23

- 发布来源：https://github.com/yt-dlp/yt-dlp/releases
- 对应源码：https://github.com/yt-dlp/yt-dlp/tree/2026.11.23
- 主要许可证：Unlicense，全文见 `third_party/licenses/yt-dlp-LICENSE.txt`。

## FFmpeg / FFprobe 9.1 essentials_build-www.gyan.dev

- 二进制构建来源：https://www.gyan.dev/ffmpeg/builds/
- FFmpeg 对应上游源码：https://github.com/FFmpeg/FFmpeg/tree/n9.1
- 当前二进制参数包含 `--enable-gpl --enable-version3`，主要许可证文本见 `third_party/licenses/FFmpeg-COPYING.GPLv3.txt`、`FFmpeg-COPYING.GPLv2.txt` 和 `FFmpeg-LICENSE.md`。
- essentials build 包含的外部库及其构建信息以构建方发布页和对应项目源码为准。

## wxWidgets 3.2.8

- 官方源码包：https://github.com/wxWidgets/wxWidgets/releases/download/v3.2.8/wxWidgets-3.2.8.zip
- 许可证：wxWindows Library Licence，全文见 `third_party/licenses/wxWidgets-3.2.8-licence.txt`。
- 应用静态链接 wxWidgets；构建时若源码项目的 `third_party/wxWidgets-3.2.8.zip` 不存在，CMake 会从上面的官方地址下载（该 ZIP 体积较大，不随仓库提交）。

本说明用于提供组件来源和主要许可证，不表示已对实际二进制中的全部第三方依赖完成法律合规审计。
