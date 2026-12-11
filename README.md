# wps2pdf

用 **WPS Office 原生排版引擎**在 Linux 上把 Office 文档转成 PDF 的命令行工具。
支持无头运行，适合批处理和脚本化场景。

> 本项目不是 WPS 官方项目，与金山办公无关。使用前请自行安装并合法授权 WPS Office。

## 特性

- **三类格式**
  - Writer：`doc` `docx` `wps` `wpt` `dot` `dotx` `rtf` `odt` `txt` `html`
  - 表格：`xls` `xlsx` `xlsm` `et` `ett` `csv` `ods`
  - 演示：`ppt` `pptx` `pps` `dps` `dpt` `odp`
- **无头运行**：自动使用 Xvfb，不需要桌面会话
- **纯 C++ 后端**：直接调用 WPS 的 RPC 接口，不依赖 Python
- **批量处理**：目录递归、保持子目录结构、多 worker 并行
- **转换选项**：页码范围、标题书签、PDF/A、打开加密文档、另存其他格式
- **常用 PDF 工具**：合并、拆分、按页提取、加密、解密、压缩、信息
- **失败自愈**：单个文件失败会重建连接并重试
- **配置持久化**：默认并行数、重试次数等写入配置文件

## 依赖

| 依赖 | 用途 |
|---|---|
| WPS Office for Linux | 排版引擎（必需） |
| `poppler-utils` | 合并、拆分、提取页、信息 |
| `ghostscript` | 压缩、PDF/A、加密、解密 |
| `unzip` | 读取文档字体信息 |
| `xvfb` | 无头运行 |
| `qtbase5-dev`、`g++` | 仅编译时需要 |

Debian/Ubuntu 系安装：

```bash
sudo apt install poppler-utils ghostscript unzip xvfb qtbase5-dev g++
```

WPS Office 需自行从官方渠道安装。

## 安装

```bash
git clone https://github.com/xiaofami/wps2pdf.git
cd wps2pdf
./install.sh
```

`install.sh` 会：

1. 检查 WPS 和依赖；
2. 获取 WPS RPC SDK（头文件和运行库，**不随仓库分发**，安装时下载）；
3. 编译 C++ 工具；
4. 安装到 `~/.local/bin`；
5. 生成默认配置。

安装完成后确认 `~/.local/bin` 在 `PATH` 中。

## 用法

### 转换

```bash
wps2pdf 报告.docx                     # 输出 报告.pdf
wps2pdf -o out/ 报告.docx 表格.xlsx   # 指定输出目录
wps2pdf -y 报告.docx                  # 覆盖已存在
wps2pdf 目录/                         # 递归转换，保持子目录结构
wps2pdf --jobs 4 -y 目录/             # 4 个 worker 并行
```

每个文件会输出进度和耗时：

```
[开始] 报告.docx (12 页)
OK   报告.docx -> 报告.pdf  (3.2s)
```

### 转换选项

```bash
wps2pdf --pages 2-5 合同.docx         # 只导出第 2-5 页
wps2pdf --bookmarks 报告.docx         # 由标题生成书签
wps2pdf --pdfa 报告.docx              # 生成 PDF/A
wps2pdf --password 123 加密.docx      # 打开加密文档
wps2pdf --to txt 报告.docx            # 另存为 docx/doc/rtf/txt/html/odt
wps2pdf --to csv 表格.xls             # 表格另存 xlsx/xls/csv
wps2pdf --to pptx 演示.pptx           # 演示另存 pptx/ppt
wps2pdf --retry 3 报告.docx           # 失败重试
wps2pdf --jobs 4 目录/                # 并行
```

### PDF 工具

```bash
wps2pdf merge -o 合.pdf a.pdf b.pdf
wps2pdf split -o 目录/ a.pdf
wps2pdf extract 1-3,5 -o 摘录.pdf a.pdf
wps2pdf encrypt --password 123 -o 加密.pdf a.pdf
wps2pdf decrypt --password 123 -o 解密.pdf 加密.pdf
wps2pdf compress --level screen -o 小.pdf 大.pdf
wps2pdf info a.pdf
wps2pdf fonts check a.docx
```

批量时 `-o` 视为目录：

```bash
wps2pdf compress -o 输出目录/ a.pdf b.pdf c.pdf
```

### 帮助

```bash
wps2pdf --help
wps2pdf --version
```

## 配置

`~/.config/wps2pdf/config`：

```bash
WPS2PDF_JOBS=1          # 默认并行数
WPS2PDF_RETRY=1         # 失败重试
WPS2PDF_USE_XVFB=1      # 1=用 Xvfb，0=用当前桌面
WPS2PDF_TIMEOUT=300     # 单个转换超时（秒）
```

命令行参数优先于配置。

## 工作原理

- 通过 WPS 提供的 RPC 接口启动 `office6/wps|et|wpp` 进程；
- 整次运行共享一个 Xvfb，转换期间不关闭（避免 X 消失导致子进程崩溃）；
- 每个 worker 使用独立的 HOME，避免相互干扰；
- 转换完成后清理进程和临时目录；
- PDF 加工由 `poppler-utils` 和 `ghostscript` 完成。

## WPS 崩溃修复（可选，异常保护）

正常情况下**不需要打补丁**：工具在一次运行内共享一个 Xvfb，转换期间不关闭，
WPS 子进程不会遇到“X 消失”的触发条件。实测无补丁跑 100 文件 × 2 轮、
并发 8 × 20 × 4 轮、短任务 10 次，均为 0 崩溃。

补丁只在异常场景作为保险：Xvfb 自己崩溃、被外部杀掉、连接数耗尽，或你用
桌面版 WPS 遇到远程桌面断连时。需要时再打，不影响正常使用。

WPS 在 X 不可用（连接失败、Xvfb 关闭）时，创建平台对象会失败，而部分代码
没有判空就解引用，表现为 `transerr` 段错误。本项目对九处做了最小补丁：

| 库 | 偏移 | 函数 | 补丁 |
|---|---|---|---|
| `libQt5GuiKso.so` | `0x12113e` | `createEventDispatcher` | 空指针时返回 NULL |
| `libQt5GuiKso.so` | `0x12116e` | `eventDispatcherReady` | 跳过 dispatcher 调用 |
| `libQt5GuiKso.so` | `0x11d468` | `init` 的 `platform_theme` | 跳到已有的 NULL 分支 |
| `libQt5GuiKso.so` | `0x11d4f1` | `init` 的 themeHint | 跳过主题提示 |
| `libQt5GuiKso.so` | `0x11aef4` | `QSessionManager` 构造 | 跳过 sessionManager |
| `libQt5CoreKso.so` | `0x25ff5e` | `QCoreApplicationPrivate::init` | 跳过 `moveToThread/setParent` |
| `libQt5WidgetsKso.so` | `0x199c4b` | `QApplicationPrivate::init` 的 `platform_theme` | 跳到已有 NULL 分支 |
| `libQt5WidgetsKso.so` | `0x19bc80` | `QApplicationPrivate::desktopStyleKey` | 跳到已有 NULL 分支 |
| `libQt5WidgetsKso.so` | `0x199c7a` | `QApplicationPrivate::init` 的 eventDispatcher | 跳过 posted events |

所有补丁只在指针为空时改变行为，正常路径的指令和地址不变；代码写在原有的
对齐填充区，不改变文件大小和函数布局。仅适用于 **WPS 12.8.2**，工具会校验
原指令，版本不符时拒绝执行。

```bash
sudo ./scripts/patch-qtfix.sh          # 打全部补丁，自动备份原始库
./scripts/patch-qtfix.sh --check       # 查看状态
sudo ./scripts/patch-qtfix.sh --rollback
```

注意：

- 修改的是系统目录下的 WPS 库，需要 root；原始库备份在
  `~/.local/share/wps2pdf/qtfix/orig/`；
- 会同步更新 WPS 的 `md5sums.txt`，否则自检可能报告文件损坏；
- WPS 升级会覆盖这两个库，升级后需重新执行（`wps2pdf` 启动时会提示）；
- 认证 SDK（`libkintranetauthsdk.so`）的崩溃点未处理，属于极端场景，
  工具侧的自动重试仍是兜底。

## 已知限制

- **必须能启动 X**：WPS 只带 `xcb` 平台插件，没有 `offscreen` 插件，
  `QT_QPA_PLATFORM=offscreen` 会被忽略；无显示器的机器依赖 Xvfb 提供虚拟显示，
  不能直接无图形运行（系统 Qt 的 offscreen 插件与 WPS 的 `kso_qt` 命名空间
  不兼容，加载会失败）。
- 需要已安装 WPS Office；建议 12.1 系列（`install.sh` 会优先使用系统库，
  版本不匹配时从 SDK 包获取兼容的运行库）。
- WPS 在高并发下偶发内部崩溃，工具会自动重建连接重试；串行最稳定。
- `--pdfa` 的 PDF/A 由 Ghostscript 后处理，字体会被重写。
- 页码范围只支持一个连续区间。
- 无 GUI 环境依赖 Xvfb。

## 许可

- 本项目代码：MIT（见 `LICENSE`）
- 第三方组件与分发注意：见 `LEGAL.md`、`NOTICE`

本项目不包含 WPS 的 SDK 头文件、运行库、字体或安装包；
安装时由脚本从公开来源获取。
