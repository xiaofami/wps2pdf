# 第三方组件与分发注意

本文件说明项目里各部分的权利归属，供开源发布前核对。
不是法律意见，正式发布请走单位合规流程。

## 1. 本项目的代码

`wps2pdf`（bash 调度）、`wps2pdf-cpp/et/ppt`、`wpsfont`、文档、
`install.sh` 等由本项目作者编写，采用 **MIT**（见 `LICENSE`）。

## 2. WPS SDK 头文件

`sdk-include/` 来自 WPS 官方 C++ SDK（版权 Kingsoft office），
许可原文要点：

- 允许以源码或二进制形式再分发；
- 必须保留版权声明和免责声明；
- **不得修改**，不得仅以该软件本身单独销售；
- 不得用 Kingsoft 名义为衍生产品背书。

因此头文件可以随项目分发（保留原版权头），但不能改动。

## 3. WPS 运行库（`cpp/lib/*.so`）

这些 `.so` 是 **WPS Office 安装包的一部分**，版权归金山，
受 WPS Office 最终用户许可协议（EULA）约束，**不属于**上述头文件许可。

建议（已落实）：

- **开源仓库不分发头文件和库**（`.gitignore` 排除，`check-release.sh` 会检查）；
- `scripts/setup-sdk.sh` 在安装时获取：头文件从 `wpsrpc-sdk` 下载，
  库优先复制系统 WPS 的 12.1 版本，否则从同一个 SDK 包获取；
- 使用者应自行安装合法授权的 WPS Office；
- 若确实需要随包分发，请先确认 WPS EULA 是否允许。

## 4. WPS 字体

`/usr/share/fonts/wps-office` 下的字体属于 WPS 安装内容，
不要随项目分发。

## 5. 字体

工具只读取字体的嵌入许可信息用于报告，不修改任何字体文件。
遇到受限字体时，由 WPS 自行处理（通常会转成图片）。

## 6. pywpsrpc

早期版本使用过 `pywpsrpc`（MIT，作者 Weitian Leung）。现已移除，
不再作为依赖；如需引用其代码，请保留其 MIT 声明。

## 7. 其它系统工具

项目调用 `poppler-utils`（GPL）、`ghostscript`（AGPL）、`unzip`、
`xvfb` 等外部程序，均为运行时调用，不链接、不分发。
各工具的许可由其自身决定。

---

## 发布检查清单

- [ ] 仓库不包含 `cpp/lib/`、WPS 安装包、字体文件
- [ ] 保留 `LICENSE` 和本文件
- [ ] `sdk-include/` 保留 Kingsoft 版权头（未修改）
- [ ] README 写明“需自行安装合法授权的 WPS Office”

- [ ] 项目名不暗示 WPS 官方
