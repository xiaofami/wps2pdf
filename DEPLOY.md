# 部署与引擎评估

## 一、WPS 排版引擎能否抽离？

### 结论：不能抽成独立 SDK，但可以整体封装部署。

原因（基于本机实测）：

| 事实 | 数据 |
|---|---|
| WPS 安装总体积 | 2.6 GB |
| `office6/wps` 主程序 | 2.8 MB（很小） |
| 它依赖的运行时库/插件 | `office6/` 下数百个 `.so` + 197 个 addons |
| 自带字体 | 113 MB |
| 必要的 Qt 定制库 | `libQt5CoreKso.so.5` 等（非标准 Qt） |
| RPC 客户端库 | `librpcwpsapi_wpsqt.so` 只是**客户端**，不包含排版逻辑 |

关键点：

1. **`librpcwpsapi_wpsqt.so` 不是引擎**，它只负责启动 `office6/wps` 进程并与之 RPC 通信；
   真正的排版、分页、字体、导出都在那个 GUI 进程里。
2. WPS 没有提供 Linux 版的独立排版 SDK（只有 RPC SDK）。
3. 引擎与 Qt GUI 库、197 个插件、字体配置深度耦合，硬抽出来的成本高于收益，
   且版本升级即失效。
4. 无 GUI 环境的问题，本项目已经用 **Xvfb** 解决，不需要抽引擎。

### 可行的封装层级

| 方案 | 是否可行 | 说明 |
|---|---|---|
| 抽独立排版库 | ❌ | 没有官方接口 |
| 便携包（tar.gz + 安装脚本） | ✅ | 同架构、离线可用，仍需目标机装 WPS |
| Docker 镜像 | ✅ | 最干净，镜像内装 WPS + 工具，宿主无需 GUI |
| deb/rpm 包 | ✅ | 适合内网软件源分发，依赖系统 WPS |

---

## 二、部署脚本（便携包）

`install.sh` 会：

1. 检查 WPS 和系统依赖；
2. 用 `g++` 重新编译三个 C++ 工具；
3. 安装到 `~/.local/bin`；
4. 生成默认配置。

用法：

```bash
tar xzf wps2pdf-portable.tar.gz
cd wps2pdf-portable
./install.sh
```

不装 Python、不装 pywpsrpc。

---

## 三、Docker 方案

```dockerfile
FROM ubuntu:20.04
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y \
      wget xvfb poppler-utils ghostscript unzip \
      qtbase5-dev g++ libglu1-mesa libxrender1 libxext6 libsm6 \
    && rm -rf /var/lib/apt/lists/*

# 需要自行下载 WPS Linux deb（许可原因不随镜像分发）
COPY wps-office_*.deb /tmp/
RUN dpkg -i /tmp/wps-office_*.deb || apt-get -f install -y

COPY cpp /opt/wps2pdf/cpp
COPY wps2pdf /opt/wps2pdf/wps2pdf
RUN cd /opt/wps2pdf/cpp && \
    g++ -std=c++14 -fPIC -I sdk-include -I sdk-include/common \
      $(pkg-config --cflags Qt5Core) wps2pdf_cpp_batch.cpp \
      -o /opt/wps2pdf/wps2pdf-cpp \
      -L lib -lrpcwpsapi_wpsqt \
      -L /opt/kingsoft/wps-office/office6 -l:libQt5CoreKso.so.5 \
      -Wl,--allow-shlib-undefined $(pkg-config --libs Qt5Core)

ENTRYPOINT ["/opt/wps2pdf/wps2pdf"]
```

使用：

```bash
docker build -t wps2pdf .
docker run --rm -v "$PWD:/work" wps2pdf -o /work/out /work/a.docx
```

镜像内 `xvfb-run` 已由入口脚本处理，宿主机不需要 X。

> 注意：WPS 的 EULA 和授权需要自行确认；本仓库不分发 WPS 安装包。

---

## 四、无 GUI 环境清单

| 需求 | 本机方案 |
|---|---|
| 无桌面 | `Xvfb`（`xvfb-run -a`） |
| 无 Python | C++ 工具 + bash |
| 无 pdftk | `gs` + `poppler-utils` |
| 无字体环境 | 复制 WPS 字体到 `/usr/share/fonts/wps-office` |
| 离线 | 便携包内自带 SDK 库与源码，只需目标机有 WPS |

最小系统依赖：`bash coreutils findutils grep sed unzip fontconfig xvfb poppler-utils ghostscript`。
