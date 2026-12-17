# MediaDownloader 开发计划

> 文档状态：修订版开发计划（v0.2）  
> 目标版本：v0.1（基础下载功能）  
> 开发语言：C++17  
> GUI：wxWidgets  
> 构建系统：CMake  
> 下载引擎：yt-dlp 独立进程

## 1. 项目目标

开发一款轻量、跨平台的桌面媒体下载工具，目标平台为 Windows、Linux 和 macOS。应用自身使用 C++ 和 wxWidgets 实现，不内嵌浏览器内核，不自行实现媒体下载协议，而是通过创建子进程调用 yt-dlp 完成下载。

第一版只提供最基本的下载流程：用户输入一个媒体 URL，指定保存目录和文件名，应用启动 yt-dlp 下载，并在界面中显示任务状态和基本进度。

### 1.1 第一版支持范围

- Windows、Linux、macOS 桌面环境。
- 用户手动输入 HTTP/HTTPS 媒体 URL。
- 普通 MP4 等可直接下载的媒体文件。
- 普通、未加密且不依赖 Token 的 M3U8/HLS 地址。
- 用户指定保存目录和文件名（文件名不含扩展名，由 yt-dlp 根据实际结果确定扩展名；若目标文件已存在，自动在文件名主体后追加 `-%d` 序号）。
- 一个下载任务对应一个 yt-dlp 子进程。
- 支持任务排队、启动、进度显示、完成、失败、无响应超时终止和取消。
- 应用随包提供对应平台的 yt-dlp；同时随包提供 FFmpeg/FFprobe，以提高媒体处理和 HLS 下载兼容性。

### 1.2 第一版明确不做

- 带 Token、需要动态鉴权或需要特殊请求头的 M3U8。
- 加密 M3U8、DRM 内容或任何 DRM 绕过功能。
- 浏览器插件、网页解析增强、Cookie 登录和账号授权。
- 视频预览、格式选择、音频提取、转码、字幕下载。
- 暂停/恢复、断点续传管理界面、自动重试。
- 代理配置、复杂网络设置和下载限速设置。
- 自动更新程序或自动更新 yt-dlp/FFmpeg。

以上功能可以在基础版本稳定后评估，不应影响第一版的架构简洁性。

## 2. 技术选型

| 模块 | 选型 | 说明 |
|---|---|---|
| 开发语言 | C++17 | 使用标准库管理任务数据、字符串和容器 |
| GUI | wxWidgets | 使用原生桌面控件，不依赖 Chromium |
| 构建 | CMake | 统一管理三大平台的构建流程 |
| 下载引擎 | yt-dlp standalone binary | 每个任务启动一个独立进程 |
| 媒体处理 | FFmpeg + FFprobe | 随应用分发，作为 yt-dlp 的配套外部工具 |
| 配置 | wxFileConfig 或简单 INI | 保存最近使用的下载目录等少量设置 |
| 日志 | 应用内日志模块 (`AppLogger`) | 按天滚动输出至 `logs/yyyy-MM-dd.log`，记录任务状态与错误 |

建议将 wxWidgets 作为 GUI 层使用。第一版不需要引入 Qt、Electron、数据库或复杂依赖注入框架。

## 3. yt-dlp 与 FFmpeg 的关系

### 3.1 yt-dlp 能否独立运行

可以。yt-dlp 并不要求所有下载任务都必须安装 FFmpeg：

- 普通 MP4 等单一媒体文件的 HTTP 直链，通常可以由 yt-dlp 自身完成下载。
- yt-dlp 提供原生 HLS/M3U8 下载器，部分标准 M3U8 可以在没有 FFmpeg 的情况下下载。
- 但当视频和音频分别下载、需要合并时，yt-dlp 需要 FFmpeg。
- 音频提取、转码、封装格式转换以及其他部分后处理也需要 FFmpeg/FFprobe。
- 部分 HLS 地址或媒体封装场景可能需要调用 FFmpeg；不能假定所有 M3U8 都能在没有 FFmpeg 时成功。

### 3.2 第一版的处理决定

第一版将 FFmpeg 和 FFprobe 作为**随应用提供的推荐配套工具**，但不把它们设计成每个下载任务的硬性前置条件：

1. 启动时分别检测 yt-dlp、ffmpeg、ffprobe 是否存在并可执行。
2. yt-dlp 必须存在，否则显示明确错误并禁止启动下载。
3. FFmpeg/FFprobe 缺失时，仍允许可能不需要它们的直链任务运行，同时在设置/日志中提示部分任务或后处理可能失败。
4. 找到 FFmpeg 时，通过 yt-dlp 的 `--ffmpeg-location` 参数显式传入 **`ffmpeg` 所在目录的绝对路径**（yt-dlp 会自动在该目录下定位 `ffmpeg` 与 `ffprobe`），不依赖用户系统的 `PATH`。
5. 不强制指定 HLS 必须使用原生下载器或 FFmpeg 下载器，让 yt-dlp 按自身逻辑选择，以减少不必要的兼容性限制。

### 3.3 随包文件布局

Windows（以及 Linux 便携解压版）将工具直接放在主程序可执行文件所在的**应用程序根目录**，同时在该目录下维护 `logs/`：

```text
MediaDownloader/
├── MediaDownloader.exe   # Linux 下为 MediaDownloader
├── yt-dlp.exe            # Linux 下为 yt-dlp
├── ffmpeg.exe            # Linux 下为 ffmpeg
├── ffprobe.exe           # Linux 下为 ffprobe
├── logs/                 # 按天滚动日志目录：yyyy-MM-dd.log
└── resources/
```

macOS 受 `.app` Bundle 签名和公证规范限制（`Contents/MacOS/` 根目录禁止放置辅助二进制），仍放入受控的 `Helpers/` 目录：

```text
MediaDownloader.app/
└── Contents/
    ├── MacOS/MediaDownloader
    ├── Helpers/yt-dlp
    ├── Helpers/ffmpeg
    ├── Helpers/ffprobe
    └── Resources/
```

通过 `ToolLocator` 屏蔽平台差异。程序应根据**主程序可执行文件的实际路径**定位工具和日志目录，不能依赖当前工作目录（Current Working Directory），因为用户可能通过快捷方式、桌面环境或终端从其他目录启动程序。

工具路径应按操作系统和 CPU 架构选择正确版本，并保留可执行权限。Linux/macOS 发布时尤其需要验证文件权限、系统 ABI、签名和系统安全策略。

## 4. 总体架构与线程模型

```text
┌─────────────────────────────────────────────────────────────┐
│                    MainFrame (仅 GUI 主线程)                  │
│  URL / 保存目录 / 文件名 / 下载任务列表 / 进度渲染             │
└──────────────▲─────────────────────────────────┬────────────┘
               │ wxQueueEvent / 线程安全快照投递  │ 提交/取消任务指令
┌──────────────┴─────────────────────────────────▼────────────┐
│            DownloadManager (内部互斥锁保护任务表)            │
│  任务创建、文件名冲突自动编号、排队、并发限制(2)、超时监控      │
└──────────────────────────────▲─────────────────┬────────────┘
                               │ 回调/事件通知    │ 启动/终止子进程
┌──────────────────────────────┴─────────────────▼────────────┐
│            YtDlpRunner (独立子进程 + 管道读取/轮询)           │
│  参数构造、启动子进程、排空 stdout/stderr、活跃时间戳更新       │
│  ProgressParser 进度解析、退出码处理、进程树强杀               │
└─────────────────────────────────────────────────────────────┘
```

### 4.1 线程安全与 GUI 更新机制

为彻底避免多线程数据竞争导致的界面崩溃，第一版严格遵循以下并发约束：

1. **GUI 线程单向访问原则**：所有 wxWidgets 窗口和控件（`MainFrame` 及其子控件）**只能在主线程（GUI 线程）访问和修改**。后台工作线程或进程回调严禁直接调用任何 UI 刷新方法。
2. **数据所有权与锁边界**：
   - `DownloadManager` 持有所有 `DownloadTask` 的权威状态，并使用 `std::mutex` 保护任务集合与状态变更。
   - 锁粒度仅限于更新内存字段与队列调度，**绝不在持有互斥锁期间执行进程启动、进程等待或磁盘 I/O**。
3. **跨线程事件通知（快照机制）**：
   - 当 `YtDlpRunner` 解析到新进度或进程状态变更时，先在 `DownloadManager` 中加锁更新对应任务状态，并生成一份只读的值拷贝快照 `DownloadTaskSnapshot`（仅包含 `std::uint64_t`、`double`、`std::string` 等纯值类型，不含任何指针或进程句柄）。
   - 通过 `wxQueueEvent` 将携带该快照的自定义 `wxThreadEvent` 投递到 `MainFrame` 的事件队列中，由主线程安全刷新列表行。
   - **进度刷新节流**：为防止高频输出刷爆 GUI 事件队列，同一任务的普通进度事件合并或限频投递（例如每 100ms 最多投递一次进度更新；状态切换如 `Completed`/`Failed`/`Cancelled` 则立即投递）。
4. **生命周期安全**：`MainFrame` 关闭或销毁前，必须通知 `DownloadManager` 停止向界面投递事件，并等待所有活动子进程清理完毕后再退出程序。

### 4.2 模块职责

| 模块 | 职责 |
|---|---|
| `MainFrame` | 主窗口、输入控件、任务列表、按钮和基于快照的界面刷新（仅限主线程） |
| `DownloadTask` | 保存单个任务的 URL、输入基名、最终解析基名、输出路径、状态、进度、速度、最后活跃时间、退出码和错误摘要 |
| `DownloadManager` | 线程安全地管理任务集合、冲突文件名自动追加 `-%d`、任务队列、最大并发数、30 秒无响应超时巡检以及任务生命周期 |
| `YtDlpRunner` | 为一个任务启动一个 yt-dlp 子进程，排空输出、记录活跃时间并负责进程树终止 |
| `ProgressParser` | 解析 yt-dlp 输出中的结构化进度行 |
| `ToolLocator` | 定位并检查应用程序根目录（或 macOS Helpers）下的 yt-dlp、FFmpeg、FFprobe |
| `AppConfig` | 读取和保存少量应用设置 |
| `AppLogger` | 线程安全地按天写入 `logs/yyyy-MM-dd.log`，执行 URL 脱敏与日志体积控制 |

第一版只有一个下载引擎，因此暂时不必提前抽象通用的多引擎插件体系。将 `YtDlpRunner` 与任务管理、GUI 分开即可；未来确实加入其他下载引擎时再抽象统一接口。

## 5. 下载任务设计

### 5.1 任务数据

建议的初始数据结构如下，实际实现时可根据 wxWidgets 字符串类型统一采用 `wxString`：

```cpp
enum class DownloadStatus
{
    Queued,
    Starting,
    Downloading,
    PostProcessing,
    Completed,
    Failed,
    Cancelling,
    Cancelled
};

struct DownloadTask
{
    std::uint64_t id{};
    std::string url;
    std::string saveDirectory;
    std::string requestedFileName; // 用户输入的原始文件名（不含扩展名）
    std::string resolvedFileName;  // 冲突处理后的实际文件名基名（如 video 或 video-1，不含扩展名）
    std::string outputFilePath;    // 完成后由 __MD_FILE__ 回填的完整路径

    DownloadStatus status{DownloadStatus::Queued};
    bool cancelRequested{false};   // 区分用户主动取消与 30 秒超时终止
    bool timedOut{false};

    double progress{0.0};
    bool progressKnown{false};
    double speedBytesPerSecond{0.0};
    std::int64_t downloadedBytes{0};
    std::int64_t totalBytes{0};
    std::int64_t lastActivityEpochMs{0}; // 最近一次收到输出或字节变化的时间戳

    long processId{-1};
    int exitCode{-1};
    std::string errorMessage;
};
```

### 5.2 状态流转

```text
Queued -> Starting -> Downloading -> PostProcessing -> Completed
                    \-> Failed (进程非零退出 / 启动失败)
                    \-> Cancelling -> Cancelled (用户主动取消)
                                   \-> Failed (30秒无响应超时强杀)
```

- 任务只有在真正启动子进程后才进入 `Starting`，同时初始化 `lastActivityEpochMs`。
- 进度数据可用时进入 `Downloading` 并更新进度与活跃时间戳。
- yt-dlp 完成媒体合并或后处理时，进入 `PostProcessing`。
- 子进程以退出码 0 正常结束，且未触发取消或超时时，标记为 `Completed`。
- 子进程以非零退出码结束时，标记为 `Failed`，保存错误摘要和退出码。
- 用户取消任务时，设置 `cancelRequested = true`，进入 `Cancelling`；确认进程及其子进程结束后标记为 `Cancelled`。
- 若任务连续 30 秒无任何输出且无字节增长，设置 `timedOut = true`，进入 `Cancelling` 并终止进程树；进程退出后标记为 `Failed`，错误信息提示“下载超时（30秒无响应）”。

总大小无法确定时，`progressKnown` 设置为 `false`，界面显示已下载大小和速度，不显示虚假的百分比。

### 5.3 目标文件冲突与自动重命名策略（`-%d`）

由于最终扩展名在下载结束前由 `%(ext)s` 动态决定，第一版采用**基于基名（Base Name）的冲突检测与自动编号**：

1. **命名格式**：若用户指定文件名 `<baseName>` 在保存目录下已存在同名文件，则按顺序尝试 `<baseName>-1`、`<baseName>-2`、`<baseName>-3`……（即 `-%d` 格式，追加在文件名主体之后、扩展名之前，例如 `movie-1.mp4`、`movie-2.mkv`）。
2. **存在性判定规则**：检查目标目录下是否存在任意以 `<candidateBaseName>.` 开头的已存在文件（含已下载文件及未清理临时文件），同时比对当前 `DownloadManager` 队列中处于活动/排队状态的同目录任务已占用的 `resolvedFileName`，确保多任务并发时不会产生重名竞争。
3. **检查时机**：在任务真正启动子进程前（由 `Queued` 转为 `Starting` 时）最终锁定 `resolvedFileName` 并传入 `-o <resolvedFileName>.%(ext)s`，界面列表同步展示实际保存的文件基名。
4. **半成品清理**：当任务因取消、超时或失败终止时，尝试清理当前任务遗留的 `<resolvedFileName>.*.part` 和 `<resolvedFileName>.*.ytdl` 临时文件，避免污染目录。

### 5.4 并发策略与超时巡检

- 每个运行中的任务独占一个 yt-dlp 子进程。
- `DownloadManager` 控制同时运行的任务数量，第一版默认最多 2 个；其余任务进入队列。
- 由主线程定时器（例如每 1 秒触发一次 `wxTimer`）驱动 `DownloadManager::Tick()`：
  1. 检查所有处于 `Starting`、`Downloading`、`PostProcessing` 的任务，若 `now - lastActivityEpochMs >= 30000ms`（30 秒），触发超时终止流程；
  2. 检查处于 `Cancelling` 且超过兜底时间（如 5 秒）仍未退出的任务，再次执行强制进程树终止并记录告警日志；
  3. 调度 `Queued` 任务补位启动。

### 5.5 暂停与恢复

第一版不实现暂停/恢复。取消任务和断点续传不是同一概念：yt-dlp 在特定服务器支持 Range 请求等条件下可能继续未完成下载，但不能保证所有 URL 都可续传。第一版只实现取消，并在取消后自动清理当前任务的 `.part`/`.ytdl` 临时文件。

## 6. yt-dlp 子进程调用设计

### 6.1 调用原则

- 使用 wxWidgets 的异步进程管理能力（`wxProcess` + `wxExecute` 异步模式），或基于平台原生管道/进程组封装异步 I/O，确保对子进程树终止和管道非阻塞读取的完全掌控。
- 传递可执行文件路径和参数数组，不拼装 Shell 命令字符串，禁止使用 `system()`。
- 重定向并持续排空标准输出和标准错误，避免管道缓冲区写满导致子进程阻塞。
- 每当从 `stdout` 或 `stderr` 读取到任意字节时，立即刷新该任务的 `lastActivityEpochMs`，防止大文件正常下载期间误触发 30 秒超时。

### 6.2 参数构造

第一版使用如下参数语义（实际实现中每一项都是独立 argv 参数，不包含 Shell 引号）：

```text
--ignore-config
--no-overwrites
--newline
--progress-template
 download:__MD_PROGRESS__%(progress.status)s|%(progress.downloaded_bytes)s|%(progress.total_bytes)s|%(progress.total_bytes_estimate)s|%(progress.speed)s|%(progress.eta)s
--print
 after_move:__MD_FILE__%(filepath)s
-P
 <用户选择的绝对保存目录>
-o
 <冲突处理后的 resolvedFileName>.%(ext)s
--ffmpeg-location
 <应用程序根目录（macOS 为 Contents/Helpers 目录）>
<用户输入的 URL>
```

注意事项：

1. `--ignore-config` 用于避免用户机器上的 yt-dlp 配置文件意外改变本程序的行为。
2. `--no-overwrites` 作为最后一道防线，确保即使在极端并发竞态下也不会静默覆盖已有文件。
3. `--newline` 配合进度模板，使进度输出便于按行解析。
4. 自定义前缀 `__MD_PROGRESS__` 和 `__MD_FILE__` 用于将程序协议行与普通日志区分。
5. 使用 `%(ext)s` 保留 yt-dlp 判断出的扩展名，不把 M3U8 的结果强制命名为 MP4。
6. 仅在启动检测确认 `ffmpeg` 存在时传入 `--ffmpeg-location`，且统一传入 **`ffmpeg` 可执行文件所在的目录路径**（即 Windows/Linux 下的应用程序根目录）。
7. URL、保存路径和文件名必须作为独立参数传入；参数数组方式可避免空格、特殊字符和 Shell 注入问题。

### 6.3 进度解析

`ProgressParser` 只处理带 `__MD_PROGRESS__` 前缀的行，并将其拆解为：

- 当前状态；
- 已下载字节数；
- 实际总字节数；
- 估算总字节数；
- 下载速度；
- 预计剩余秒数。

总大小优先采用实际总字节数；实际总大小不存在时采用估算总大小；二者都不可用时标记为未知进度。

解析器需要处理：

- stdout 数据分块到达，单次读取不一定刚好是一整行；
- Windows 的 CRLF、Unix 的 LF 以及单纯 `\r` 刷新的行；
- 空字段、`NA`、`None` 等无效或不可用值；
- UTF-8 文本和不同平台的路径编码；
- yt-dlp 普通日志与进度协议行混合输出。

`__MD_FILE__` 行用于记录后处理完成后的最终文件路径。最终任务是否成功仍以进程退出状态为准，不能仅凭出现文件路径就判定成功。

### 6.4 标准输出、标准错误和日志

- stdout：解析进度协议行、最终文件路径；其他内容作为普通日志。
- stderr：记录警告和错误文本，保留最近一段缓冲内容（如最近 4KB）供任务详情展示。
- stdout 与 stderr 必须同时、持续排空，不能只读取其中一个。
- 不应因为出现普通 warning 就直接把任务标记失败；应结合进程退出码判断。
- 日志中应避免不必要地长期保存可能包含敏感查询参数的完整 URL。

### 6.5 取消任务与超时强杀（进程树清理）

无论是用户主动点击取消，还是触发 **30 秒无响应超时**，都必须终止整个下载进程树（包括 yt-dlp 派生出的 `ffmpeg.exe` 子进程）：

- **Windows**：创建进程后立即将其关联到专属的 **Windows Job Object**（设置 `JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`），终止任务时调用 `TerminateJobObject` 一次性结束 `yt-dlp.exe` 及其所有子进程。
- **Linux / macOS**：启动子进程时创建独立进程组（`setpgid(0, 0)`），终止时向整个进程组发送信号（先 `SIGTERM`，若短时间内未退出则升级为 `SIGKILL`）。
- 析构函数安全兜底：`YtDlpRunner` 或 `DownloadManager` 析构时确保已终止并回收所有关联句柄，不发生悬挂进程或析构死锁。

## 7. 配置与日志持久化设计

### 7.1 配置文件 (`AppConfig`)

- 保存内容：最近一次使用的保存目录等基础偏好设置。
- 存储位置：优先保存在程序根目录下的 `config.ini`；若所在目录无写权限（如系统受保护安装目录），自动回退到系统标准用户配置目录（`wxStandardPaths::Get().GetUserConfigDir()`）。

### 7.2 日志规范 (`AppLogger`)

- **存储路径**：默认存放在应用程序根目录下的 `logs/` 文件夹内（即 `<程序可执行文件所在目录>/logs/`）。若程序根目录无写权限，自动回退到用户本地数据目录下的 `logs/` 并提示。
- **按天滚动规则**：
  - 每天生成一个独立日志文件，文件名格式严格为 **`yyyy-MM-dd.log`**（例如 `2026-11-26.log`）。
  - 每次写入日志时检查当前本地日期，若跨天则自动关闭旧文件句柄并切换打开新日期的 `yyyy-MM-dd.log`。
- **线程安全与格式**：
  - 内部使用 `std::mutex` 保证多线程并发写日志安全。
  - 日志行格式：`[yyyy-MM-dd HH:mm:ss.zzz] [LEVEL] [Task#<id>] <Message>`。
- **隐私与体积控制**：
  - URL 脱敏：写入日志前剥离 URL 中的查询参数（Query String，保留 `scheme://host/path`），避免长期明文留存临时签名 Token 或敏感参数。
  - 单文件大小保护：若单日日志文件超过上限（如 20MB），停止写入详细输出日志仅保留关键错误记录，防止异常死循环输出占满磁盘。

## 8. 第一版 UI

主窗口尽量保持单页、简单，不模仿完整下载站或迅雷的复杂布局。

### 8.1 输入区域

| 控件 | 说明 |
|---|---|
| URL 输入框 | 输入一个 HTTP/HTTPS 视频或音频 URL |
| 保存目录输入框 | 显示目标目录 |
| 浏览按钮 | 打开目录选择对话框 |
| 文件名输入框 | 输入不含扩展名的目标文件名 |
| 开始下载按钮 | 校验输入并创建任务 |

### 8.2 任务列表

每个任务至少展示：

- 文件名（若触发自动重命名，展示实际文件名如 `video-1`）；
- 状态（含“排队中 / 下载中 / 后处理 / 已完成 / 失败(超时) / 已取消”）；
- 进度条或未知进度提示；
- 已下载大小/总大小；
- 下载速度；
- 取消操作。

任务失败后可查看简要错误信息。第一版不需要复杂的任务详情页，使用列表行内状态或简单对话框即可。

### 8.3 输入检查

- URL 必须非空，第一版限制为 HTTP/HTTPS。
- 保存目录必须存在且可写；可选择自动创建用户指定目录。
- 文件名不能为空，剥离首尾空白字符，校验不包含路径分隔符（`/`、`\`）、非法字符（`< > : " / \ | ? *` 及控制字符）以及 Windows 保留设备名（`CON`、`PRN`、`AUX`、`NUL`、`COM1`~`COM9`、`LPT1`~`LPT9`）。
- 目标文件若已存在，**不再弹窗阻塞用户**，而是自动按 `-%d` 规则生成不冲突的文件名（并在任务列表和日志中体现）。
- 校验通过后创建 `Queued` 任务。

## 9. 建议代码目录

```text
MediaDownloader/
├── CMakeLists.txt
├── README.md
├── LICENSE
├── third_party/
│   └── licenses/
├── include/
│   ├── AppConfig.h
│   ├── AppLogger.h
│   ├── DownloadTask.h
│   ├── DownloadManager.h
│   ├── MainFrame.h
│   ├── ProgressParser.h
│   ├── ToolLocator.h
│   └── YtDlpRunner.h
├── src/
│   ├── main.cpp
│   ├── AppConfig.cpp
│   ├── AppLogger.cpp
│   ├── DownloadManager.cpp
│   ├── MainFrame.cpp
│   ├── ProgressParser.cpp
│   ├── ToolLocator.cpp
│   └── YtDlpRunner.cpp
├── resources/
│   └── icons/
├── logs/                 # 运行时自动生成，放入 .gitignore
├── tools/
│   └── README.md
└── tests/
    ├── ProgressParserTests.cpp
    └── DownloadManagerTests.cpp
```

`tools/` 下的实际二进制文件由各平台的打包流程放入；不建议把不同操作系统的可执行文件混在同一个安装包中。

## 10. 构建与发布

### 10.1 构建

- CMake 负责生成跨平台工程。
- 通过 `find_package(wxWidgets ...)` 或项目选定的依赖管理方式查找 wxWidgets。
- Windows、Linux、macOS 分别建立独立构建和打包流程。
- 第一阶段先完成 Windows x64 开发和验证，再移植到 Linux、macOS；架构设计从一开始保持跨平台。

### 10.2 工具版本管理

- 在项目中记录经过测试的 yt-dlp、FFmpeg、FFprobe 版本号和下载来源。
- 不在运行时自动下载或自动替换工具。
- 发布包中附带工具版本说明及其许可证文件。
- 升级 yt-dlp 或 FFmpeg 后执行回归测试，避免上游行为变化影响输出解析。

### 10.3 许可证审查

分发第三方二进制前必须检查具体构建产物的许可证，而不能只看项目主页上的主许可证名称：

- yt-dlp 官方说明指出，不同发布产物包含的第三方组件和许可证可能不同；尤其 PyInstaller 打包的可执行文件可能包含 GPLv3+ 许可代码。
- FFmpeg 的许可证取决于具体构建选项和所启用的组件，可能涉及 LGPL 或 GPL 条款。
- wxWidgets、yt-dlp、FFmpeg 及其构建依赖应分别保留许可证和必要声明。
- 如果将来以闭源或商业方式分发，需要在正式发布前完成许可证兼容性审查。

## 11. 开发阶段与交付物

### 阶段 1：项目骨架、日志与工具定位

工作内容：

- 建立 CMake + wxWidgets 项目；
- 创建主窗口和最小输入界面；
- 实现 `ToolLocator`，按可执行文件路径定位程序根目录下的 `yt-dlp`/`ffmpeg`/`ffprobe`；
- 实现 `AppLogger` 按天滚动写入 `logs/yyyy-MM-dd.log`；
- 启动时检查 yt-dlp 版本和工具可用性。

交付物：能够启动的跨平台 GUI 骨架；Windows 下可从程序根目录定位 `yt-dlp.exe` 与 `ffmpeg.exe`，并正常生成当日日志文件。

### 阶段 2：单任务进程调用与超时保护

工作内容：

- 实现 `YtDlpRunner`；
- 用异步进程方式启动 yt-dlp；
- 正确传入 URL、保存目录和输出模板；
- 分别读取 stdout 和 stderr，持续更新任务活跃时间戳；
- 实现 30 秒无响应超时强杀及进程树清理。

交付物：从 GUI 输入 URL 后，可以调用 yt-dlp 将文件保存到指定目录，超时卡死可自动终止。

### 阶段 3：线程安全进度通知与状态展示

工作内容：

- 实现结构化进度模板；
- 实现 `ProgressParser`；
- 通过 `wxQueueEvent` 快照机制将任务状态和进度安全地通知 GUI 主线程；
- 显示速度、文件大小、百分比或未知进度。

交付物：单任务下载进度可实时显示，完成和失败状态准确，无跨线程 UI 异常。

### 阶段 4：多任务队列、`-%d` 自动重命名和取消

工作内容：

- 实现 `DownloadManager`；
- 一个任务对应一个子进程；
- 加入队列和 2 并发上限限制；
- 实现同名文件自动追加 `-1`/`-2` 命名及冲突规避；
- 实现取消任务、进程树清理及 `.part`/`.ytdl` 临时文件清理。

交付物：可管理多个任务，任务之间相互独立，不阻塞主界面。

### 阶段 5：跨平台验证与打包

工作内容：

- 完成 Windows、Linux、macOS 的工具定位和路径适配；
- 适配可执行权限、应用 Bundle 和平台架构；
- 处理工具缺失、启动失败和系统安全策略提示；
- 整理许可证、第三方声明和版本清单。

交付物：三大平台的基础可运行版本和对应打包说明。

## 12. 测试计划与验收标准

| 编号 | 测试场景 | 验收标准 |
|---|---|---|
| T01 | 普通 MP4 直链 | 文件下载成功，文件名和保存目录正确 |
| T02 | 普通未加密 M3U8 | 在 yt-dlp/FFmpeg 能力范围内成功下载，输出扩展名合理 |
| T03 | 路径包含空格和中文 | 可以成功创建文件，不发生参数截断或乱码 |
| T04 | URL 含查询参数和特殊字符 | 参数完整传递，且日志中已自动脱敏查询参数 |
| T05 | 高频进度刷新与多任务并发 | 界面持续流畅响应，无跨线程 UI 断言或崩溃 |
| T06 | 并发队列上限控制（>2 个任务） | 同时最多运行 2 个子进程，第 3 个保持排队，前序结束/取消后自动补位 |
| T07 | URL 无效或服务器拒绝访问 | 任务标记失败，显示可诊断错误信息 |
| T08 | 下载卡死超过 30 秒无响应 | 30 秒后自动强杀 yt-dlp 及 FFmpeg 子进程树，任务标记为 `Failed` 并提示超时 |
| T09 | yt-dlp / FFmpeg 定位 | 从非程序目录启动时，仍能正确定位程序根目录下的 `yt-dlp.exe` 与 `ffmpeg.exe` |
| T10 | 用户主动取消任务 | 状态经 `Cancelling` 变为 `Cancelled`，子进程树完全退出，残留 `.part` 文件被清理 |
| T11 | 目标文件已存在（单任务及并发） | 自动在文件名后追加 `-1`、`-2`（扩展名之前），不覆盖已有文件，并发同名任务互不冲突 |
| T12 | 按天滚动日志写入 | 正确生成 `程序根目录/logs/yyyy-MM-dd.log`，跨天自动切换新文件，并发写入无乱码 |

第一版验收重点是：下载成功率、线程安全性、取消与超时强杀可靠性、自动重命名准确性、UI 不阻塞，以及不同平台上的工具路径和进程行为正确。

## 13. 风险与注意事项

1. **M3U8 兼容性不是绝对的。** M3U8 可能引用不同封装的分片、初始化段或特殊媒体信息；第一版仅承诺支持 yt-dlp/FFmpeg 能正常处理的普通、未加密资源。
2. **下载速度和总大小可能未知。** 某些服务器不提供 Content-Length，或 HLS 资源需要分片下载，UI 必须支持未知进度。
3. **取消与超时终止涉及进程树。** yt-dlp 可能调用 FFmpeg，必须通过 Job Object / 进程组彻底结束整个进程树，而不只是结束 yt-dlp 主进程。
4. **跨平台二进制不通用。** yt-dlp、FFmpeg 和 FFprobe 都要按 OS/CPU 架构准备相应版本，macOS 需遵循 `.app` Bundle 布局规范。
5. **工具输出格式可能变化。** 通过自定义进度模板和版本锁定降低解析风险，并在升级 yt-dlp 后执行回归测试。
6. **文件名必须跨平台校验。** Windows、Linux、macOS 对文件名字符、保留字和大小写的处理有差异。
7. **许可证需要提前检查。** 发布时应针对下载的具体二进制构建审查许可证和再分发条件。

## 14. 第一版完成定义

满足以下条件即可认为 v0.1 完成：

- wxWidgets 主窗口可正常启动；
- 用户可以输入 HTTP/HTTPS URL、选择保存目录和输入文件名；
- 应用可以从程序根目录调用 yt-dlp 和 FFmpeg，而不依赖系统 PATH；
- 一个任务对应一个 yt-dlp 子进程，最多 2 个并发；
- 同名文件自动追加 `-%d` 编号，不静默覆盖；
- 普通 MP4 直链和范围内的普通 M3U8 可以下载；
- 可以线程安全地显示任务状态、进度、下载速度和错误信息；
- 30 秒无响应自动强杀超时任务，用户也可主动取消任务并清理子进程树；
- 按天滚动生成 `logs/yyyy-MM-dd.log` 日志；
- Windows 版本完成验证，并具备 Linux/macOS 的构建和打包路径。

## 15. 官方参考资料

- yt-dlp 项目及 README：<https://github.com/yt-dlp/yt-dlp>
- yt-dlp 命令行参数和进度模板：<https://github.com/yt-dlp/yt-dlp#usage-and-options>
- yt-dlp FAQ：<https://github.com/yt-dlp/yt-dlp/wiki/FAQ>
- wxWidgets 官方网站：<https://wxwidgets.org/>
- wxWidgets API 文档：<https://docs.wxwidgets.org/>
- CMake 文档：<https://cmake.org/documentation/>
- FFmpeg 法律与许可证说明：<https://ffmpeg.org/legal.html>

---

**建议实施顺序：先在 Windows 上完成“主窗口 + `ToolLocator` + `AppLogger` + `yt-dlp.exe` 子进程直链下载”，再依次叠加 30 秒超时保护、线程安全进度刷新、`-%d` 自动重命名和并发任务队列。**