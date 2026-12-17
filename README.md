# MediaDownloader

轻量的 Windows 桌面媒体下载工具。粘贴链接后自动判断：直链直接下载，普通网页先用 yt-dlp 探测可选分辨率与字幕，选好即下。

基于 C++17 + wxWidgets 3.2（静态链接）+ CMake；探测与下载通过子进程调用 yt-dlp，音视频合并与后处理交给 FFmpeg。

> **English:** MediaDownloader is a lightweight Windows desktop downloader for video and audio. Direct media links (`.mp4`, `.m3u8`, `.mp3`, …) download immediately; normal web pages are probed with yt-dlp first so you can pick a resolution and subtitles. The UI is available in Simplified Chinese and English.

当前版本：**v0.0.1**（Windows x64）

## 功能

### 下载

- **直链直下**：地址路径以 `.mp4`、`.m3u8`、`.mp3` 等常见媒体扩展名结尾时，点“开始下载”或在输入框按回车立即下载，不做探测。
- **普通地址先探测**：自动通过配置的代理调用 yt-dlp，弹出格式列表（按分辨率 + 帧率 + 编码去重，区分“仅视频，需合并音轨”与“自带音轨”）和字幕多选列表（默认勾选英语）。点“确定”后立即下载，并把视频标题自动填入“文件名”（已按 Windows 文件名规则净化）。
- **探测结果缓存**：结果按 URL 保存到 `probe-cache.json`（最多 20 条）。同一地址再次下载直接复用上次结果，对话框顶部显示探测时间，可点“重新探测”强制刷新。
- **探测失败兜底**：显示具体原因与处理建议，并询问是否仍按 yt-dlp 默认格式直接下载。
- **并发与排队**：一个任务对应一个 yt-dlp 进程，最多 2 个并发，其余自动排队。
- **进度与状态**：显示百分比（或未知进度）、已下载/总大小、速度、ETA；状态列显示“下载中 / 下载成功 / 下载失败”，失败任务整行标红，最新任务置顶。
- **字幕独立成阶段**：字幕失败只记为警告，任务显示“下载成功（有警告）”，已下载的视频文件保留。
- **不覆盖已有文件**：同名文件自动使用 `-1`、`-2` 等序号。
- **取消与超时**：可取消选中任务；30 秒无输出/无进展自动终止，并清理 `.part` / `.ytdl` 临时文件；Windows Job Object 会连同 yt-dlp 派生的 FFmpeg 子进程一起结束。

### 网络

- **代理**：在 `config.ini` 中配置代理主机与端口，默认 `127.0.0.1:10808`；主机留空或端口为 0 表示直连。
- **Cookie**：`cookies_from_browser` 支持 `auto`（先不带 Cookie 探测，失败后改用 Chrome Cookie）、`none`、`chrome`、`edge`、`file:C:\path\cookies.txt`。读取浏览器 Cookie 需要该浏览器完全退出。

### 界面

- **晴空蓝浅色主题**：白色圆角卡片、浅蓝圆角输入框、蓝→青渐变主按钮；自绘任务列表带进度条、悬停与选中高亮。
- **中英文即时切换**：“语言 / Language”菜单切换后立即生效并记忆，无需重启。
- **错误文本不乱码**：yt-dlp / FFmpeg 的输出按 UTF-8 处理，并兼容 Windows 本地代码页（如 GBK），中文系统报错也能完整显示。
- **应用图标**：内嵌 16–256 px 多尺寸，窗口、任务栏与资源管理器保持一致。

## 快速开始

1. 下载并解压发布包 `MediaDownloader-v0.0.1-Windows-x64.zip`（已包含 `yt-dlp.exe`、`ffmpeg.exe`、`ffprobe.exe`）到任意可写目录。
2. 运行 `MediaDownloader.exe`，底部显示 “yt-dlp ready … | FFmpeg/FFprobe ready” 即表示工具就绪。
3. 粘贴 URL，确认保存目录（会记住上次使用的目录），点“开始下载”或直接回车。
4. 直链立即开始下载；普通地址在弹窗中选分辨率、勾字幕，点“确定”。

任务加入队列后 URL 和文件名会自动清空，保存目录保留，方便连续添加任务。选中任务可取消，失败后可查看错误摘要；详细诊断信息在程序目录的 `logs/yyyy-MM-dd.log`。

## 配置

首次保存设置后，程序目录下会生成 `config.ini`：

```ini
proxy_host=127.0.0.1          # 代理主机 IP 或域名；留空表示直连
proxy_port=10808              # 代理端口（1–65535）；0 表示直连
cookies_from_browser=auto     # auto | none | chrome | edge | file:C:\path\cookies.txt
language=zh_CN                # zh_CN 或 en
last_save_directory=D:\Videos
```

程序目录不可写时，配置、探测缓存和日志回退到 `%LOCALAPPDATA%\MediaDownloader`。日志按天滚动，URL 的查询参数会脱敏。

## 从源码构建

前置条件：Windows 10/11 x64、Visual Studio 2022（含“使用 C++ 的桌面开发”与 CMake 工具）。

仓库不包含工具二进制，先把它们放到源码根目录：

| 工具 | 开发时使用的版本 | 获取 |
| --- | --- | --- |
| yt-dlp | 2026.11.23 | https://github.com/yt-dlp/yt-dlp/releases |
| FFmpeg / FFprobe | 9.1 essentials build | https://www.gyan.dev/ffmpeg/builds/ |

然后在 PowerShell 中运行：

```powershell
powershell -ExecutionPolicy Bypass -File .\scripts\build_windows.ps1 -Configuration Release
```

脚本会配置、编译并运行测试；加 `-Package` 可生成 `dist/` 下的 ZIP 发布包。首次构建通过 CMake FetchContent 获取 wxWidgets 3.2.8 源码（`third_party/wxWidgets-3.2.8.zip` 存在则直接使用，否则从官方地址下载）并静态编译，耗时较长；后续构建复用 `build/` 目录。

手动命令：

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DMD_FETCH_WXWIDGETS=ON
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
cpack --config build/CPackConfig.cmake -C Release -B dist
```

已安装 wxWidgets 3.2+ 时可设 `-DMD_FETCH_WXWIDGETS=OFF` 并用 `CMAKE_PREFIX_PATH` 指定位置；不需要测试可加 `-DMD_BUILD_TESTS=OFF`。

程序按 `MediaDownloader.exe` 的实际路径定位工具，不依赖当前工作目录或系统 `PATH`。FFmpeg/FFprobe 缺失不会阻止启动，但音视频合并、部分 HLS 与其他后处理可能失败。

## 目录结构

```text
src/ include/      应用与核心库源码（C++17）
tests/             单元测试（md_tests）
resources/         应用图标、清单与资源脚本
assets/            图标源文件
scripts/           构建与图标生成脚本
third_party/       工具版本说明与许可证文本
design/            界面设计稿
```

## 测试

`md_tests` 覆盖进度解析、最终路径与重名处理、URL 脱敏、日志写入、工具定位、中英文本切换、探测 JSON 解析与整理（去重、默认分辨率、默认英文字幕）、探测参数与代理/Cookie 方案生成、探测缓存的序列化与淘汰、标题到文件名的净化，以及非 UTF-8 错误文本的解码兜底。

## 已知限制

- 不支持 DRM、加密或动态鉴权的 M3U8、站点账号登录、暂停/恢复与自动更新。
- YouTube 等站点可能触发 bot 校验，需要有效的浏览器 Cookie（Chrome 需完全退出）才能探测或下载。
- 仅支持 HTTP/HTTPS 地址；实际能否下载取决于资源本身、网络状况与 yt-dlp/FFmpeg 的能力。

请只下载你有权访问和保存的内容。

## 第三方组件与许可证

- 工具版本与来源：`third_party/TOOL_VERSIONS.md`
- 源码链接与说明：`THIRD_PARTY_NOTICES.md`
- 许可证文本：`third_party/licenses/`

本项目源码以 MIT 许可发布（见 `LICENSE`）。yt-dlp（Unlicense）、wxWidgets（wxWindows Library Licence）与 FFmpeg（当前构建包含 GPL 组件）各自的许可独立适用；分发包含这些二进制的发布包时，请遵守对应许可证的义务。
