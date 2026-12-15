# PicoNano 构建、运行与验证

## 正式发布交接与本机收尾

每次正式发布都要把下列命令交给本机发布人。将示例标签换成本次正式标签，在 Windows 的 `D:\dev\windssea\pico_nano` 主工作树、`main` 分支执行，使用装有 `tools/requirements-ota.txt` 的 Python 3.11+ 环境。先等 GitHub Release 公开和 Pages 部署成功。GitHub Actions 在云端运行，无法触发本机磁盘清理。此命令接替过去临时编写的线上回读脚本，无需另行调用删除命令。

```powershell
python tools/release_closeout.py v1.4.5
```

工具拒绝非正式版本、草稿、预发布和非最新标签。复用发布包及 OTA 公钥验签逻辑，匿名回读 GitHub 六个附件、Pages 安装器清单、九个固件文件与八个网页文件。逐字节匹配后自动清理，任一核验失败均停止。Gitee 镜像另行记录。工具不推送、不发布、不轮询，也不连接设备。仅做离线预览时追加 `--preview`。

清理仅在本机 `build-dev` 内逐文件执行。按语义版本保护实际存在的最近三个正式版目录，兼容 `release-1.4.3`、`release-143` 与 `v143-release`。保留其余发行包、归档、签名、密钥、开发环境、备份、用户数据、脚本、性能和验收记录。仅考虑指定测试路径的生成帧、宣传工程的指定渲染帧和 webpack 缓存、已列入 Ninja 编译规则的指定对象、与保留 ZIP 内容相同的指定源码副本。报告中的文件名与摘要、抽检图、链接、近期文件、跟踪文件和不明确的项目均受保护。执行前请结束相关构建和渲染。工具使用互斥锁，删除前独占打开文件并复核身份与内容。

交接时核对命令退出码和打印的 `build-dev/release-closeout/<标签>-<时间戳>/`。正式成功需有 `verified.json`、动作前的 `manifest.json`、逐项 `deleted.txt` 和 `report.json` 的 `complete` 状态。向用户报告版本、数量、逻辑字节、可用空间变化、跳过原因、异常与报告路径。核验失败或清理不完整时单独报告当前阶段和已完成数量，排除原因后重跑同一收尾命令，无需重新发布。

## AI看板

Windows 桌面管理器可勾选 Codex、Antigravity、Grok Build、DeepSeek Harness，查看当前发送到设备的会话和更新时间。运行 `powershell -ExecutionPolicy Bypass -File tools/install_agent_dashboard.ps1` 安装到当前用户环境并创建「PicoNano AI看板」桌面快捷方式。安装器需要支持 Tk 的 Python 3、py 启动器与安装依赖所需的网络；可传 `-Python` 指定解释器。首次选择设备的 COM 端口后，「自动检测」会按设备 USB 序列号重新识别。管理器独占所选串口，切换前请退出旧的命令行桥接器。

在「接入设置」中将 hook 合并到对应客户端的配置，修改前自动备份已有文件。Codex 可在「设置 → Hooks」查看和信任新增的具体命令。Grok Build 可直接读取本地会话日志，合并 hook 后也可收到客户端推送。DeepSeek Harness 桌面版和 CLI 的 v4 压缩会话日志由管理器自动读取。在「接入设置 → 检查本地会话」可核对最近事件。取消勾选会清除该来源在本机看板中的缓存并停止显示；选择会保留到下次启动。窗口最小化、点击「收起到托盘」或关闭主窗口，均继续监控。点击托盘图标或再次打开快捷方式可恢复同一窗口；在托盘菜单选「退出」结束进程。刷机或诊断前可点「暂停 USB」释放端口，操作完后点「连接 USB」。

在设备打开「书库 → 娱乐 → AI看板」（右下角），顺时针横放。右上角的插头图标表示电脑端心跳是否在线，短按中键返回娱乐。空闲页点「查看演示」可预览四种黑白像素宠物，再点「切换演示」可轮看十种工作状态。四个会话保留大四宫格，第五个仅缩小下排，到六个时两排各三张。超过六个时总览约每六秒轮播，末页按实际人数排。点卡片可停在详情，点「全部会话」恢复轮播；总数降至六个即自动停播。桌面和设备均优先显示待确认与活动中的会话。五分钟无新事件时，每种客户端最多显示最近更新的一条超时会话，放在列表末尾。「本轮结束」保留五分钟，随后桌面和设备同步隐藏；该会话再次工作时自动出现。电脑安装 Python 3 和 pyserial，关闭占用目标串口的监视器；USB-C 使用支持数据的线。以下命令在仓库根目录运行，按实际端口替换 COM3。AI看板只读显示，审批仍在原客户端处理。

```powershell
python -m pip install pyserial
python -m serial.tools.list_ports
python tools/agent_workbench.py bridge --port COM3
```

保持桥接进程运行。另一终端可发送一条自定义事件核对链路，或将此入口用于自己的 DeepSeek API 应用。相同客户端与会话名会更新原卡片。

```powershell
python tools/agent_workbench.py report codex trial testing --project PicoNano
python tools/agent_workbench.py report codex trial waiting --project PicoNano
python tools/agent_workbench.py report codex trial close
```

自动接入时，运行 `python tools/agent_workbench.py config codex`（也可选 `antigravity`、`grok`、`deepseek`），在实际运行该客户端的电脑生成命令。把输出**合并**到该客户端的 hook 配置，保留已有规则，并按客户端提示启用或信任。脚本仅输出配置，不修改用户目录。Codex 使用 `~/.codex/hooks.json`；Antigravity 使用工作区 `.agents/hooks.json` 或 `~/.gemini/config/hooks.json`；Grok Build 终端使用 `~/.grok/hooks/piconano.json`。仅通过命令行桥接器接收 DeepSeek hook 时，可启用 `@deepseek-ai/dsh-hooks-codex` 并将 `configPath` 指向独立生成的 DeepSeek 配置。各客户端和桌面版本所发事件不同。[Codex Hooks](https://learn.chatgpt.com/docs/hooks) · [Antigravity Hooks](https://antigravity.google/docs/hooks) · [Grok 终端 Hooks](https://docs.grok.com/build/features/hooks) · [DeepSeek Harness 适配](https://github.com/deepseek-ai/deepseek-harness/blob/master/packages/experimental/hooks-codex/README.md)

开发预览可运行 `python tools/dev.py sdl-run` 后使用 `tools/run_sim.ps1 -Demo`，进入同一入口。要在可见模拟器接收本机事件，将桥接命令改为 `python tools/agent_workbench.py bridge --snapshot-file build-dev/workbench.pnw`。模拟器用文件替换 USB 端口。退出AI看板或锁屏会结束设备接收；刷机、诊断或 USB 传书前先在电脑用 Ctrl+C 结束桥接。

## 1.4.5 正式构建（2026-12-15）

固件源码 `9fa02eaf96c7001c66d98dfcfcd002962287d595`。ESP-IDF v6.1 板级配置叠加 `sdkconfig.defaults` 和 `sdkconfig.ble-turner`，启用 NimBLE 与蓝牙翻页，PSRAM 120 MHz。应用 5,577,760 字节，SHA-256 为 `64571092a76c8125b3730d6b986d3cd95e4a70aee9ba711c78c9afdb2051d7f1`。6 MiB 槽剩余 713,696 字节，距 90% 上限 5,662,310 字节还有 84,550 字节。独立 CI 关闭蓝牙，PSRAM 80 MHz，应用 5,336,000 字节，SHA-256 为 `06579c08d1830655e86efd5c07edf5ce11b9f65db110df70e971d8750964d89b`。

两种配置均关闭诊断控制台与性能计时。完整安装沿用 1.4.4 已资格引导，签名 OTA 用上一版 P-256 公钥验签。正式镜像未上板，硬件验收标记保持 false。竖屏设置和阅读计时的真机记录来自 1.4.4-diag。

## 1.4.4 正式构建（2026-12-15）

固件源码 `d85be7fc95a10b37926e990fae2fc1ac6cbdc781`。ESP-IDF v6.1 板级配置叠加 `sdkconfig.defaults` 和 `sdkconfig.ble-turner`，启用 NimBLE 与蓝牙翻页，PSRAM 120 MHz。应用 5,577,168 字节，SHA-256 为 `ef04908761d526a15c8bd8119e7829dd31923e9409cef68df2147ae74d2df773`。6 MiB 槽剩余 714,288 字节，距 90% 上限 5,662,310 字节还有 85,142 字节。独立 CI 关闭蓝牙，PSRAM 80 MHz，应用 5,335,376 字节，SHA-256 为 `0cfeae89056d2437c264c9af96076535180a2e06e1117e0d2a6794b086db2a5e`。

两种配置均关闭诊断控制台与性能计时。完整安装沿用 1.4.3 已资格引导，签名 OTA 用上一版 P-256 公钥验签。正式镜像未上板，硬件验收标记保持 false。双栏往返与预览首次返回的既有真机记录来自 1.4.3-diag。

## 1.4.3 正式构建（2026-12-15）

固件源码 `eb31da0a48e87c111f19c1650fb59eefd17fef39`。ESP-IDF v6.1 板级应用启用 NimBLE 和蓝牙翻页，PSRAM 为 120 MHz，普通分配优先使用片内内存的阈值为 512 字节。应用大小 5,568,352 字节，SHA-256 为 `00b27ad946d1406b7c8eb8a6076b2939d41b1886aae7399302bbf35afcebdb46`。6 MiB 槽剩余 723,104 字节，距签名 OTA 上限 5,662,310 字节还有 93,958 字节。独立 CI 关闭蓝牙，PSRAM 为 80 MHz，应用大小 5,326,432 字节，SHA-256 为 `4e22911a14420c09a4f03f01ce4f9d3c3cff4f8450edd670aa5ab444ad9dad3f`。

两种配置均关闭诊断控制台与性能计时。完整安装沿用 1.4.2 已资格引导，签名 OTA 由原 P-256 公钥验签。生产镜像未上板，硬件验收标记保持 false。诊断版小图上传期间 DMA 可用空间最低仅 1772 字节，历史行尾损坏的原因未单独确认。

## 1.4.2 正式构建（2026-12-14）

固件源码 `5f5786622dffadbff6aae5355be80e258acbcda6`。ESP-IDF v6.1 板级应用启用 NimBLE 与蓝牙翻页，PSRAM 为 120 MHz，大小 5,566,320 字节，SHA-256 为 `5699198bb771365bd3afbf5cf27c8d375450eea151df451eff8f886a40230bbf`。6 MiB 槽剩余 725,136 字节，距旧设备签名 OTA 上限 5,662,310 字节还有 95,990 字节。独立 CI 关闭蓝牙，PSRAM 为 80 MHz，应用为 5,324,400 字节，SHA-256 为 `73116115fa47f613a420443cfa19039b0b45fd3e0a29a7426554e9d08bbb89dd`。

两种构建均关闭诊断。升级包、完整安装包、离线网页安装器与签名 OTA 共用板级应用，沿用 1.4.1 的引导与 P-256 公钥。正式镜像未做真机验收，`hardware_acceptance` 和 `verifiedOnHardware` 均为 false。

## 1.4.1 正式构建（2026-12-14）

固件源码 `f4bc8a4fcaa6986cf12674c25113548d307b9631`。锁定 ESP-IDF v6.1 的正式板级应用为 5,534,464 字节，SHA-256 为 `6c8d91178dd0aaddbea01395f5d8a41b2b7e389e8ee16a1849d4690a0761b96c`。6 MiB 槽剩余 756,992 字节（12.03%），旧设备签名 OTA 上限 5,662,310 字节，余量 127,846 字节。独立 CI 应用为 5,293,120 字节（SHA-256 `2c60b306afd3d4071f24b339b3e5ee30eb89b3dc990bced1329e101ba948ffa6`）。

板级构建启用 NimBLE 与蓝牙翻页，默认用户偏好关闭；合入 v1.4.1 热修复（阅读热切换字体防 36 KiB 任务栈溢出重启重构与 48 KiB 提栈、失败回滚 UAF/双栏残留/返回页字体标签刷新修复、横屏 2×2 主页阅读节奏与最近阅读全部样式兼容、长按书籍操作/我的摘录/文件管理/长按查词 4 个核心弹窗 1216×684 横屏适配及多项横屏基础体验修复）。保留数据升级、完整安装、离线网页安装与签名 OTA 使用同一板级应用，沿用原 P-256 信任锚和已资格引导。正式镜像的 `hardware_acceptance` 与 `verifiedOnHardware` 为 false；按用户要求严格保留本机 COM3 真机现有调试固件不变。

## 1.4.0 正式构建（2026-12-13）

固件源码 `962ee890e173a7cf1893ffd3c83c7e0886d4e98a`。锁定 ESP-IDF v6.1 的正式板级应用为 5,516,592 字节，SHA-256 为 `d2a864f47244ef5ab2e5cf7dcd2accb03735ccd74b7c3bb6bab9ad04e14eb76d`。6 MiB 槽剩余 774,864 字节（12.32%），旧设备签名 OTA 上限 5,662,310 字节，余量 145,718 字节。独立 CI 应用为 5,275,152 字节（SHA-256 `039b4280e26f7541a4e5e0d08114bf6037bdb6ec3e36b9a95651e085cecf2a2d`）。

板级构建启用 NimBLE 与蓝牙翻页，默认用户偏好关闭；叠加横屏全套功能（右手 0° / 左手 180°、2×2 横屏主页、横/竖 × 单/双栏阅读排版、1216×684 书签锁屏、横屏书架与全套设置页适配）与 Flash 方案 B 深度瘦身（移除 AI 看板并无损压缩内置字体、传书网页及游戏题库），保留全部 8 款游戏与蓝牙功能并大幅提升 OTA 余量。保留数据升级、完整安装、离线网页安装与签名 OTA 使用同一板级应用，沿用原 P-256 信任锚和已资格引导。正式镜像的 `hardware_acceptance` 与 `verifiedOnHardware` 为 false；按用户要求严格保留本机 COM3 真机现有调试固件不变。

## 1.3.10 正式构建（2026-12-12）

固件源码 `85b2dabff8d60d6378c232ec03f15a9bd160683b`。锁定 ESP-IDF v6.1 的正式板级应用为 5,661,728 字节，SHA-256 为 `5847513a850d16d44cc19cca1b8dd8ef53c4a8d3fddbff49ec67e7a71c906b4c`。6 MiB 槽剩余 629,728 字节（10.01%），旧设备签名 OTA 上限 5,662,310 字节，余量 582 字节。独立 CI 应用为 5,420,432 字节（SHA-256 `385671117c517b4821a411bfb5eb371ce22cfc3c757335c4de5087e9ab9d0251`）。

板级构建启用 NimBLE 与蓝牙翻页，默认用户偏好关闭；保留 1.3.8 的非热路径界面 `-Os` 优化与正文排版、解码及显示 `O2`。保留数据升级、完整安装、离线网页安装与签名 OTA 使用同一板级应用，沿用原 P-256 信任锚和已资格引导。正式镜像的 `hardware_acceptance` 与 `verifiedOnHardware` 为 false；按用户要求严格保留本机 COM3 真机现有调试固件不变。

## 1.3.9 正式构建（2026-12-11）

固件源码 `8b9fd10704bae81d0795fecc3473157b96191492`。锁定 ESP-IDF v6.1 的正式板级应用为 5,659,808 字节，SHA-256 为 `8e5b56eb6c363bb94d139140f8ab4e1a66c54f8440b75dc8faf70011654ced5e`。6 MiB 槽剩余 631,648 字节，旧设备签名 OTA 上限 5,662,310 字节，余量 2,502 字节。独立 CI 应用为 5,418,528 字节（SHA-256 `296fc65413c5d8888a6e9cc3ef8571277747b4866964c4cc8b92402f0d00ba85`）。

板级构建启用 NimBLE 与蓝牙翻页，默认用户偏好关闭；保留 1.3.8 的非热路径界面 `-Os` 优化与正文排版、解码及显示 `O2`。保留数据升级、完整安装、离线网页安装与签名 OTA 使用同一板级应用，沿用原 P-256 信任锚和已资格引导，旧版 v1.3.4 接收端模拟验证通过。正式镜像的 `hardware_acceptance` 与 `verifiedOnHardware` 为 false；同源码 `1.3.9-diag` 调试固件独立用于本机 COM3 验证。

## 1.3.8 正式构建（2026-12-11）

固件源码 `e45c984e4fab746c63e9a981442781f82b6afedd`。锁定 ESP-IDF v6.1 的正式板级应用为 5,657,808 字节，SHA-256 为 `d36344b5ea30e964c851283e028a30bc05287fd197a3df5f15197d631800d279`。6 MiB 槽剩余 633,648 字节，旧设备签名 OTA 上限 5,662,310 字节，余量 4,502 字节。独立 CI 应用为 5,416,464 字节。

板级构建启用 NimBLE 和蓝牙翻页，用户偏好默认关闭。排版、字体和书签弹窗按体积优化，正文排版、解码和显示保留 O2。保留数据升级、完整安装、离线网页安装与签名 OTA 使用同一板级应用，沿用原 P-256 信任锚和已资格引导。软件验证和此前 `1.3.7-diag` 上板记录分别保留，正式镜像的 `hardware_acceptance` 和 `verifiedOnHardware` 为 false。

## 1.3.7 正式构建（2026-12-10）

固件源码 `0900ba8f9469fc4966b79d34e9e03d7cc4a42c15`。ESP-IDF v6.1 板级应用 5,662,112 字节，6 MiB OTA 槽剩余 629,344 字节（10.00%），低于旧版签名上限 198 字节。SHA-256 为 `1382a53eaabd83dac1720d018fcf4902abf2f74d43621689a31d7481a5b2f23d`。独立 CI 应用 5,420,336 字节，SHA-256 为 `860bb4c0e70a7b1744febaaf5f8a865846a9a065cfce4541b399673a621371cc`。

正式板级配置开启 NimBLE 与蓝牙翻页。蓝牙管理、跳转菜单和阅读工具栏绘制按体积优化，正文排版和显示热路径继续以 O2 构建。保留数据升级包、完整安装包、离线安装器和签名 OTA 使用同一正式应用，沿用已资格引导与原 P-256 公钥。同源码的 COM3 调试固件为 5,719,936 字节，SHA-256 为 `20bb3d28cab4bd5a203bd1a4c0aca0a316007e2bba2dde24ade62c37987955fa`。设备使用调试配置完成刷写与启动核对，正式包的 `hardware_acceptance` 和 `verifiedOnHardware` 保持 false。

## 1.3.6 正式构建（2026-12-09）

固件源码 `a6e7a200bd299bf2bc688f34c8399b07fda09367`。ESP-IDF v6.1 板级应用 5,657,808 字节，6 MiB OTA 槽剩余 633,648 字节（10.07%），SHA-256 为 `ebdd9b7f31bbf1f7a3fd3e56dddfdcb58e6cf118b4e5f26965ef73fcddb41cb3`。独立 CI 应用 5,414,368 字节（SHA-256 `83c3d7d2c0be27edebf338dd56c087b769641972ceecf4c95657501fb1bf4556`），两套配置均关闭调试控制台和性能诊断。保留数据升级包、完整安装包和签名 OTA 使用同一板级应用，沿用已资格引导与原 P-256 公钥。

正式板级配置开启 NimBLE 与蓝牙翻页，默认用户偏好关闭。连接设备使用同源码的独立诊断构建，正式镜像的 ``hardware_acceptance`` 与 ``verifiedOnHardware`` 为 false。

## 1.3.6 板级蓝牙配置

正式板级构建叠加 `sdkconfig.defaults` 和 `sdkconfig.ble-turner`，沿用默认关闭的绑定偏好。CI 使用独立配置。旧版生成的 build-board/sdkconfig 可能固定旧开关，升级构建环境时保留旧目录并重新生成板级配置。打包工具会检查实际配置中的 NimBLE 与翻页器开关。

## 1.3.4 正式构建（2026-12-07）

固件源码 `bd422421386abdc40284c7ebc2a6f32c75e7c7ec`。ESP-IDF v6.1 板级应用 5,602,432 字节，6 MiB OTA 槽剩余 689,024 字节（10.95%），SHA-256 为 `44ebfb805de445fb51ff8c7bce617ecc06313a2deca909bad19ede5490365e9f`。独立 CI 应用 5,599,232 字节（SHA-256 `2418eb9db896ab5dee75ed7ee668f6780c5e0da5a3a18a75e1291b10e53f9c69`），两套配置均关闭调试控制台和性能诊断。保留数据升级包、完整安装包和签名 OTA 使用同一板级应用，沿用已资格引导与原 P-256 公钥。

本次包含四项界面交互精修（排版方案 16 槽 2×8 网格、书库 2×4 分页目录弹窗、「锁屏与唤醒」默认直达壁纸与遮罩页签、本书与全局排版「阅读方向|字号」与「边距|边距详调」5×2 网格）及 Gitee 镜像自动保留最近 5 个语义化版本；按用户要求保留已连接真机当前 `1.3.3-diag` 调试固件原样不变，未将 `1.3.4` 正式包刷入真机，`hardware_acceptance` 与 `verifiedOnHardware` 保持 `false`。

## 1.3.3 正式构建（2026-12-07）

固件源码 `1b0af2be86be38edf390b72c4f9de62954f6d695`。ESP-IDF v6.1 板级应用 5,600,992 字节，6 MiB OTA 槽剩余 690,464 字节（10.97%），SHA-256 为 `a2a62663f2c989caa10adaace120bbc4918f89e9ff2b9d2ab19106459d08164a`。独立 CI 应用 5,597,840 字节（SHA-256 `7b060388fffa93da1e8a6d7405b416b18151879de62d55bf5a1bb00bc5320c69`），两套配置均关闭调试控制台和性能诊断。保留数据升级包、完整安装包和签名 OTA 使用同一板级应用，沿用已资格引导与原 P-256 公钥。

排版重构、阅读正文长按中键（KEY2）配置与系统设置 V2 的功能及界面已基于 `d13fd8e7` 的 `1.3.2-diag` 调试固件完成真机实测；本次按用户要求保留真机当前调试固件原样不变，未将 `1.3.3` 正式包刷入真机，`hardware_acceptance` 与 `verifiedOnHardware` 保持 `false`。

## 1.3.2 正式构建（2026-12-06）

固件源码 `5a4b2b5d28856f69989e4c211a91b75ab8803ab5`。ESP-IDF v6.1 板级应用 5,592,080 字节，6 MiB OTA 槽剩余 699,376 字节（11.12%），SHA-256 为 `e90d6be777c4c144245fefd23218e37e9587cace23f8cd9742658bfd7cea67cf`。独立 CI 应用 5,588,912 字节，两套配置均关闭调试控制台和性能诊断。保留数据升级包、完整安装包和签名 OTA 使用同一板级应用。

竖排左右状态栏点击跳转、旧底部正常翻页及底部返回条还原的真机结果见[真机测试报告](READING_DEVICE_TEST_REPORT.md)。真机验收使用调试固件。

## 1.3.1 正式构建（2026-12-06）

固件源码 `279c1d5d2ff6ea04ecf333be5092cdc3185e366a`。ESP-IDF v6.1 板级应用 5,591,824 字节，6 MiB OTA 槽剩余 699,632 字节（11.12%），SHA-256 为 `8d52c8d59531a3bed4b4b3804b4b05300d276ea38e7004392e3780212236a88b`。独立 CI 应用 5,588,624 字节，两套配置均关闭调试控制台和性能诊断。保留数据升级包、完整安装包和签名 OTA 使用同一板级应用。

竖排括号宽度、阅读遮罩及每 14 页清屏的真机结果见[真机测试报告](READING_DEVICE_TEST_REPORT.md)。真机验收使用调试固件。

## 1.3.0 正式构建（2026-12-05）

固件源码 `11ba01d16ca221643a51987e297378fb1e96cb8b`。ESP-IDF v6.1 板级应用 5,589,840 字节，6 MiB OTA 槽剩余 701,616 字节（11.15%），SHA-256 为 `695338e944761773e570b27f903f397cc9aa57971a64820ba0b0eec055ea890e`。独立 CI 应用 5,586,640 字节，两套配置均关闭调试控制台和性能诊断。保留数据升级包、完整安装包和签名 OTA 使用同一板级应用。

竖排状态栏数值方向、单行显示及横排回归的真机结果见[真机测试报告](READING_DEVICE_TEST_REPORT.md)。真机验收使用调试固件。

## 1.2.9 正式构建（2026-12-05）

固件源码 `791daeaa952eaa71728bd1bbe80152eb2e398125`。ESP-IDF v6.1 板级应用 5,589,792 字节，6 MiB OTA 槽剩余 701,664 字节（11.15%），SHA-256 为 `05bc7bb8a1a06768902fc0fe938687349acb11ba0b153692ec2ece4491ac0c06`。独立 CI 应用 5,586,592 字节，两套配置均关闭调试控制台和性能诊断。保留数据升级包、完整安装包和签名 OTA 使用同一板级应用。

竖排边距、左右状态栏、正立章号、128 px 正文及横排回归的真机结果见[真机测试报告](READING_DEVICE_TEST_REPORT.md)。真机验收使用调试固件。

## 1.2.8 正式构建（2026-12-05）

固件源码 `3ad81605177c33efb17ecc3efb36a2392cf3f4cf`。ESP-IDF v6.1 板级应用 5,572,912 字节，6 MiB OTA 槽剩余 718,544 字节（11.42%），SHA-256 为 `5f6fc474fd7212ad9a45de87c8202d43a99d30c9e87332c733ec88586b9f4625`。独立 CI 应用 5,569,728 字节。两套配置均关闭诊断开关。保留数据升级包、完整安装包和签名 OTA 使用同一板级应用，离线网页安装器包含两种安装方式。

首页与书签锁屏的进度对照、连续翻页的同页时延及尚有停顿的图文章首见[真机报告](READING_DEVICE_TEST_REPORT.md)。真机测量使用调试固件。

## 1.2.7 正式构建（2026-12-05）

固件源码 `2d8ebbbf19fd1d92a0b8219d609bf288df9530f2`。ESP-IDF 6.1 板级应用 5,572,528 字节，6 MiB OTA 槽剩余 11.43%，SHA-256 为 `86e7b5aa7bb6184bb701cdc5c78c2774e94e4a20d185fd02a3bbef5673f4261c`。板级和 CI 均启用 LittleFS 闪存映射，关闭诊断开关。真实开书、翻页和截图对照见[真机报告](READING_DEVICE_TEST_REPORT.md)。正式分发使用同一板级应用、原签名公钥和已验证引导。

## 1.2.6 正式构建（2026-12-04）

固件源码为 `5c4258534a4e895c6b378a14a3304d72ad54a8da`。ESP-IDF 6.1 板级正式镜像为 5,545,664 字节，6 MiB OTA 槽剩余 11.85%，SHA-256 为 `d831b784beac6a80f57e8cf23e3b9f1b6e9a9f7492fec191d4d1ece1b1476a14`。独立 CI 配置为 5,542,432 字节。两套配置均关闭诊断功能。保留数据升级包、完整安装包、离线网页安装器和签名 OTA 使用同一板级应用，沿用已验证的引导与原签名公钥。

命名排版方案的跨书和重启真机记录见[阅读验收报告](READING_DEVICE_TEST_REPORT.md)。本次正式镜像完成构建和分发校验，硬件操作记录对应调试镜像。

## 1.2.5 正式构建（2026-12-04）

固件源码为 `0b209af0fb10c032d53f98a70250302f968b780a`。ESP-IDF v6.1 板级配置使用 120 MHz PSRAM，应用 5,517,872 字节，6 MiB OTA 槽余 773,584 字节（12.30%），SHA-256 为 `77597c0be20fa6b7d502199db1018852ba54e93e83234442c3ab6fb7820d81d3`。CI 配置使用 80 MHz PSRAM，应用 5,514,624 字节，SHA-256 为 `22096022c4e9fbd2a6a76682a5060de9ed4dd40ae06e10b3a689433b3c46cfd0`。两个构建均已关闭诊断开关。

完整包沿用 1.2.4 的已资格引导，OTA 清单使用原 P-256 发布公钥验签。发布包含保留数据升级包、完整安装包、离线网页安装器、OTA 应用、签名清单与校验文件。硬件验收标记为 `false`。

## 1.2.4 正式构建（2026-12-02）

固件源码为 `aded2d3d2eebfc625b1a20ad2d8fcc1e0aba1830`。ESP-IDF v6.1 板级与 CI 配置分别使用 120 MHz 和 80 MHz PSRAM，镜像版本均为 1.2.4，诊断开关关闭。板级应用 5,162,064 字节，6 MiB OTA 槽余 1,129,392 字节（17.95%）。板级 SHA-256 为 `3b5e700c9194a66b7dd215c49f17f57f02e84db8fd7cc5ef57d97dcbc74c041a`。CI 应用 5,158,848 字节，SHA-256 为 `b3dd4a754f2198443054a4ef52756921f7a3cdff2d5a95a5babd72ab4cd7f56a`。

完整包沿用 1.2.3 的已资格引导，OTA 已用 1.2.3 的 P-256 公钥验签。三个 ZIP、OTA 应用、签名清单和校验文件均已通过分发前校验。离线网页包内含升级与完整安装两种模式、165 张素材和 3 套词典。正式镜像的硬件验收标记为 `false`。

## 1.2.3 正式构建（2026-12-01）

固件源码 `4b0d036f636f1295b191e7743784a666f4768b42`。ESP-IDF v6.1 板级与 CI 独立配置均报告版本 `1.2.3`，诊断开关全部关闭。板级应用 5,114,160 字节，6 MiB OTA 槽剩余 1,177,296 字节（18.713%），DIRAM 占用 50.81%（余 168,107 字节），SHA-256 为 `7c4d834202d2516416b70250fe31ed9f9cef830d8a881f61e06f8f3803793fb9`。CI 应用 5,110,960 字节（槽余 18.763%，DIRAM 50.08%），SHA-256 为 `b38bb4c0f9d824c02fb4426ab5af52bb1ab509e5fd1094b949fdbad44e6f2efe`。完整包沿用 1.2.2 已资格引导程序，新 OTA 清单使用既有 P-256 公钥验签通过。离线网页包提供升级与完整安装，附 165 张共享素材与 3 套离线词典。

主机 ASan/UBSan 回归（含新增阅读线避让、TXT 空行多章与扩展章名、EPUB 无 `<h1>` 段落/TOC 章节提升回归）、SDL 模拟器章首验证、安装器 Node/Python 测试及 `tools/check_docs.py` 均通过；本次未刷写连接真机，正式分发镜像的 `hardware_acceptance` 保持 `false`。

## 1.2.2 正式构建（2026-12-01）

固件源码 `8e4714b9c063c35ba06b39150aff2bb5c2b80ce7`。ESP-IDF v6.1 板级与 CI 镜像均报告版本 `1.2.2`，诊断开关关闭。板级应用为 5,110,128 字节，6 MiB OTA 槽剩余 1,181,328 字节，SHA-256 为 `ecfc836b350cb71d126678ab7d824078e3dda59acd4e9603cf2cc70f52f62f49`。CI 应用为 5,106,912 字节。完整包沿用 1.2.1 分发的引导程序，新 OTA 清单使用 1.2.1 公钥验签通过。离线网页包提供升级与完整安装，附 165 张共享素材和 3 套词典。

16 本 EPUB 的开书、双向翻页、37 次目录跳转，以及 26 款章首和 400 px 边距的真机测试使用诊断固件。正式分发镜像的硬件验收标记为 `false`。[真机测试记录](READING_DEVICE_TEST_REPORT.md)

## 1.2.1 正式构建（2026-12-01）

固件源码 `930f7229b4e39a08c386587a46a7af5085e9b044`。ESP-IDF v6.1 板级应用为 5,089,248 字节，6 MiB OTA 槽剩余 1,202,208 字节。板级应用 SHA-256 为 `ad5535cca9537efe91e3cb9e3e7f4981493d6c9873c135325f873ce74e9b5084`，CI 应用为 5,086,032 字节。完整安装包沿用上一版已验证的引导程序，签名 OTA 通过上一版公钥验签。离线网页包提供两种安装模式、165 张共享素材和 3 套词典。

本机设备刷入同源 `1.2.1-diag`，从 `ota_0` 启动，ELF 前缀 `676f304dc`。设备回报 TF 已挂载、PMU 就绪、VCOM 为 −1600 mV，首帧显示回执成功。刷前完整备份 16 MiB 闪存，刷后校验原活动槽及数据分区。正式镜像的硬件验收标记仍为 false。功能抽查见[此前的诊断真机测试](READING_DEVICE_TEST_REPORT.md)。

## 1.2.0 正式构建（2026-11-30）

固件源码 `6dd3621dc0c972a0b723a7707ffdcba75fa237e4`，两套 ESP-IDF v6.1 构建的应用描述均为 `1.2.0`。板级应用为 4,970,576 字节，6 MiB OTA 槽剩余 1,320,880 字节，SHA-256 为 `af815f3464400b6b7d00cc42c78ce04e20b3d0964979910e700135f4f92d8b3f`。CI 应用为 4,967,376 字节，SHA-256 为 `bcb349ca694172ed77ce7bd5565265862e948c93a72178abf25e5444ab450d33`。完整包复用 1.0.5 已资格引导，OTA 沿用原 P-256 公钥。

主机 ASan/UBSan 测试 413/413、工具测试 64/64、网页 Node 测试 53/53、安装器 Python 测试 22/22 及 6 项相关 SDL 窗口测试通过。离线网页包包含本版两种安装模式、165 张共享素材与 3 套词典。在同功能调试版上完成的实机验证见[真机测试报告](READING_DEVICE_TEST_REPORT.md)。正式镜像的硬件验收标记为 false。

## 1.1.9 正式构建（2026-11-27）

源码 `a8fb90b0314f595b1dc9091f232bf3fdb4cc61c0`。ESP-IDF 6.1 的板级和 CI 独立配置均完成构建及尺寸核对。板级应用 4957200 B，6 MiB OTA 槽余 21.207%，DIRAM 占用 50.68%（余 168571 B），SHA-256 为 `fbb76a67b3c670ec1faf058d73bf76b0d13622a288c5b0859ee7928e4d6d7ed5`。CI 应用 4953984 B，槽余 21.259%，DIRAM 占用 49.95%（余 171056 B），SHA-256 为 `575a4e0cdb46ade8328abd6fe614620b2fb29237e4a067aad1044e18782b4e96`。两套均为正式配置（诊断全部关闭），完整包与 OTA 沿用 1.0.5 已资格引导及原公钥。

同源主机 ASan/UBSan 全量 413/413、工具 64/64、网页与安装器 Node 53/53、安装器 Python 22/22 及 `tools/check_docs.py` 全部通过；三个安装 ZIP（含内嵌 165 张共享墨水屏素材、3 套开源词典与 12 条更新日志的离线网页安装器）、P-256 签名 OTA 与 `SHA256SUMS` 均通过本地完整性及 dry-run 发布核对。正式 `1.1.9` 镜像本身未刷入真机，`hardware_acceptance` 与 `verifiedOnHardware` 保持 `false`。

## 1.1.8 正式构建（2026-11-26）

源码 `37e0dd454748d0b567dc985548459e59841025ef`。ESP-IDF 6.1 的板级和 CI 独立配置均完成构建及尺寸核对。板级应用 4863376 B，6 MiB OTA 槽余 22.699%，DIRAM 占用 50.65%（余 168651 B），SHA-256 为 `4d2e41409b924808858053691d1cee67de68da88369ac1d5b5eb08da4f169c17`。CI 应用 4860176 B，槽余 22.750%，DIRAM 占用 49.93%（余 171136 B），SHA-256 为 `cbdf56a7b991b44b1415c4a3aaf98b51f5fca924b78a404e58eb63738087ec2e`。两套均为正式配置（诊断全部关闭），完整包与 OTA 沿用 1.0.5 已资格引导及原公钥。

同源主机 ASan/UBSan 全量 410/410、工具 63/63、网页与安装器 Node 51/51、安装器 Python 21/21 及 `tools/check_docs.py` 全部通过；三个安装 ZIP（含内嵌 3 套开源词典与 12 条更新日志的离线网页安装器）、P-256 签名 OTA 与 `SHA256SUMS` 均通过本地完整性及 dry-run 发布核对。此前已按用户授权将同功能诊断镜像刷入已连接真机 `ota_1` 备用槽完成书库顶栏、按键手势精简、7 档触控区与体感翻页开关、排版去重与章节标题直达、背景图摘录纹理高亮及长按「摘录 | 查词」双选浮条实测；正式 `1.1.8` 镜像本身未覆盖 `ota_0`，`hardware_acceptance` 与 `verifiedOnHardware` 保持 `false`。

## 1.1.7 正式构建（2026-11-26）

源码 `69f45dd1fa9333020502844289c05057e64e6f4c`。ESP-IDF 6.1 的板级和 CI 独立配置均完成构建及尺寸核对。板级应用 4859840 B，6 MiB OTA 槽余 22.755%，DIRAM 占用 50.64%（余 168683 B），SHA-256 为 `f2dee8d900a25762e555e7bd5a5febec3968144aa13ba7080a3e7226102b8923`。CI 应用 4856592 B，槽余 22.807%，DIRAM 占用 49.92%（余 171168 B），SHA-256 为 `ade796eeff2ee2a9fe89dbcc8140f117f05ff9132558acc0837bead7d5c3ff03`。两套均为正式配置（诊断全部关闭），完整包与 OTA 沿用 1.0.5 已资格引导及原公钥。

同源主机 ASan/UBSan 全量 410/410、工具 63/63、网页与安装器 Node 51/51、安装器 Python 21/21 及 `tools/check_docs.py` 全部通过；三个安装 ZIP（含内嵌 3 套开源词典与 12 条更新日志的离线网页安装器）、P-256 签名 OTA 与 `SHA256SUMS` 均通过本地完整性及 dry-run 发布核对。此前已按用户授权将同功能诊断镜像刷入已连接真机 `ota_1` 备用槽完成脚注/词典浮层、摘录无损跳转、管理页流畅度、状态栏双栏自定义、底部返回栏、边距详调 ×5/×10 及三键中键默认回首页实测；正式 `1.1.7` 镜像本身未覆盖 `ota_0`，`hardware_acceptance` 与 `verifiedOnHardware` 保持 `false`。

## 1.1.6 正式构建（2026-11-25）

源码 `e80d9ef78dcdf8644fa596cf48851d09c3074ae9`。ESP-IDF 6.1 的板级和 CI 独立配置均完成构建及尺寸核对。板级应用 4777312 B，6 MiB OTA 槽余 24.067%，DIRAM 占用 50.52%（余 169099 B），SHA-256 为 `b1431f5ab8a05e06beb7e668c7a6544072e7df3e5136650341b3b7e5fdb3ae5b`。CI 应用 4774096 B，槽余 24.118%，DIRAM 占用 49.79%（余 171584 B），SHA-256 为 `b8b84c0d07c68347a32a11e8695918d643dd38a2a8291f1194442df914077d04`。两套均为正式配置（诊断全部关闭），完整包与 OTA 沿用 1.0.5 已资格引导及原公钥。

同源主机 ASan/UBSan 设备/刷新/波纹/波形定向回归 21/21（含静态背景 `pn_device_refresh_plan_ex`、48 相同起点 GL16 `start=19, moved=26`、平铺选择性 48 相 GC16 `direct-clean`）、工具 63/63、网页与安装器 Node 51/51、安装器 Python 21/21 及 `tools/check_docs.py` 全部通过；三个安装 ZIP（含内嵌 3 套开源词典与 12 条更新日志的离线网页安装器）、P-256 签名 OTA 与 `SHA256SUMS` 均通过本地完整性及 dry-run 发布核对。另已按用户授权将同源刷新修复的诊断镜像（`4961040 B`）刷入已连接真机 `ota_1` 备用槽，完成满屏灰底（纯色中）× 4 档模式（直接/高清/极速/水波纹）及边框背景（竹影轻风）× 直接模式共 35 页连续实测（`content-transition` 误触发 0 次、周期清理均走 `direct-clean` / `ripple-clean`、零 underrun、零片内堆泄漏）；正式 `1.1.6` 镜像本身未覆盖 `ota_0`，`hardware_acceptance` 与 `verifiedOnHardware` 保持 `false`。

## 1.1.5 正式构建（2026-11-25）

源码 `3d594015ffc57fd70adfbd55e2588403ab9d1544`。ESP-IDF 6.1 的板级和 CI 独立配置均完成构建及尺寸核对。板级应用 4775440 B，6 MiB OTA 槽余 24.096%，DIRAM 占用 50.50%（余 169179 B），SHA-256 为 `625cddfdb7a77e90b703c68466c08b35c9287c5491ee41d1ed7c7176c2985dbd`。CI 应用 4772224 B，槽余 24.148%，DIRAM 占用 49.77%（余 171664 B），SHA-256 为 `13c60e1ffc70829effa13b040af6b54160ed3c97eb3ed9f05c5cce7beb700df2`。两套均为正式配置（诊断全部关闭），完整包与 OTA 沿用 1.0.5 已资格引导及原公钥。

同源主机 ASan/UBSan 全量 408/408、工具 63/63、网页与安装器 Node 51/51（含词典 `.zip` 直传、标准 `RA` DictZip 自动转换与刷机页词典/更新日志）、安装器 Python 21/21 及 `tools/check_docs.py` 全部通过；三个安装 ZIP（含内嵌 3 套开源词典与 11 条更新日志的离线网页安装器）、P-256 签名 OTA 与 `SHA256SUMS` 均通过本地完整性及 dry-run 发布核对。另已按用户授权将同源 `1.1.5-diag`（4958976 B，槽余 21.179%）刷入已连接真机 `ota_1` 备用槽验证启动，`ota_0` 正式槽与全部保护分区保持不变；正式 `1.1.5` 镜像本身未覆盖 `ota_0`，`hardware_acceptance` 与 `verifiedOnHardware` 保持 `false`。

## 1.1.4 正式构建（2026-11-25）

源码 `eb6f85fbd50b5b5d445dcaf4f75e83225a77587d`。ESP-IDF 6.1 的板级和 CI 独立配置均完成构建及尺寸核对。板级应用 4709888 B，6 MiB OTA 槽余 25.138%，DIRAM 占用 50.35%（余 169691 B），SHA-256 为 `4b82799ce789c5bcd2656d9fdc68fceea06f3c641aa107709e2a6d0965f53231`。CI 应用 4706704 B，槽余 25.189%。两套均为正式配置（诊断全部关闭），完整包与 OTA 沿用 1.0.5 已资格引导及原公钥。

主机 ASan/UBSan 无线/传输/存储/界面定向回归（21 + 7 项）、SDL 首页/导航/焦点窗口回归 8 项、工具 63/63、网页与安装器 Node 47/47、安装器 Python 20/20 及 `tools/check_docs.py` 全部通过；三个安装 ZIP、P-256 签名 OTA 与 `SHA256SUMS` 均通过本地完整性及 dry-run 发布核对。本版已按用户明确授权将 `1.1.4` 正式板级镜像同步刷入已连接真机 `ota_0`（保留原分区表、NVS、数据、壁纸及 `ota_1` 备用槽）。

## 1.1.3 正式构建（2026-11-24）

源码 `12f9c1c430670398f63360f3c78f18ffea3a8cb1`。ESP-IDF 6.1 的板级和 CI 独立配置均完成构建及尺寸核对。板级应用 4706224 B，6 MiB OTA 槽余 25.197%，SHA-256 为 `76345652e1085010d253a23ea6a75c118ab701d9ab5b6ff317299a553c0a4ac9`。CI 应用 4703040 B，槽余 25.247%。两套均为正式配置，完整包与 OTA 沿用 1.0.5 已资格引导及原公钥。

同源主机 ASan/UBSan 407/407、工具 63/63、网页 15/15、安装器 Node 25 项与 Python 19 项及 `tools/check_docs.py` 全部通过；三个安装 ZIP、P-256 签名 OTA 与 `SHA256SUMS` 均通过本地完整性核对。本机真机按用户要求保持最新 `1.1.3-diag` 诊断镜像。

## 1.1.2 正式构建（2026-11-23）

源码 `beea4b2484f4cc28bcd14aeda55f69012590ad27`。ESP-IDF 6.1 的板级和 CI 独立配置均完成构建及尺寸核对。板级应用 4622640 B，6 MiB OTA 槽余 26.525%，SHA-256 为 `8c874990d397ddcd799c8a06dbc2e6eba9aa3a94858a2b1adbbf0e9200d12702`。CI 应用 4619360 B，槽余 26.577%。两套均为正式配置，完整包与 OTA 沿用 1.0.5 已资格引导及原公钥。

三个安装 ZIP、签名 OTA、离线站点的九个固件下载和默认遮罩壁纸下载均通过本地完整性核对。安装器 Node 25 项和 Python 19 项通过。

## 1.1.1正式构建（2026-11-19）

正式构建源码`3296ccccd30051b3b2a7b07ffcb5861d95325bae`，板级应用4609200B、SHA-256 `2a79897c95e5bfdb9dd5cbe600d0592ec492db324f033660376853007e5f21d3`，6MiB槽余1682256B（26.739%）。ESP-IDF 6.1构建、size、版本/诊断关闭核验通过；完整包和签名OTA沿用1.0.5已资格引导`80193053e7c398d196e87db7b63a1eaf008ea5f368d35f918c094d5b804652e1`及原公钥。

同源主机ASan/UBSan 404/404、工具58/58、网页16/16、安装器Node 25/25与Python 18/18及`tools/check_docs.py`全部通过；升级包、完整安装包、离线网页安装器三ZIP及P-256签名OTA附件与总摘要已本地核验。此前已获用户授权将同功能版先刷入已连接设备备用槽`ota_1`供真机体验，本批正式`1.1.1`镜像本身未再覆盖刷机，真机验收范围保持以实际观察为准。

## 1.1.0正式构建（2026-11-19）

正式构建源码`94896155d91abfa9ea7a2939addb798db9ce6333`，板级应用4571264B、SHA-256 `665a7472f841e4045a3ce266c37786d4e1ce967fa99dede0efcfbda1a18f84b9`，6MiB槽余1720192B（27.342%）。ESP-IDF 6.1构建、size、版本/诊断关闭核验通过；完整包和签名OTA沿用1.0.5已资格引导`80193053e7c398d196e87db7b63a1eaf008ea5f368d35f918c094d5b804652e1`及原公钥。

同源主机ASan/UBSan 398/398、工具58/58、网页15/15、安装器Node 25/25与Python 18/18及`tools/check_docs.py`全部通过；升级包、完整安装包、离线网页安装器三ZIP及签名OTA附件与总摘要已本地核验。已获用户明确授权将本版`1.1.0`正式镜像刷入当前连接硬件`ota_0`并核验全部保护分区。

## 1.0.11正式构建（2026-11-04）

正式构建源码`36cb3066e075b8270796fd24ac5806af339acd97`，板级应用5406432B、SHA-256 `bc6a2e3a223a77eb48d9fa5c1782ce2e6c0cbca5943c62d3baf982e9aface873`，6MiB槽余14.067%；CI应用5403200B、槽余14.118%。两套SDK6.1构建、size、版本/ELF/checksum/hash与诊断关闭核验通过；完整包和签名OTA沿用1.0.5已资格引导`80193053e7c398d196e87db7b63a1eaf008ea5f368d35f918c094d5b804652e1`及原公钥。

同源软件回归与源码CI全部通过，计数与范围见[安装文档](INSTALLATION.md)。完整安装/升级/离线网页三ZIP及两个OTA文件和总摘要已本地核验，公开分发另查本批完成记录。发布后用户另行授权将同一正式镜像刷入当前设备：16MiB备份、备用ota_1写入、整镜像及选择前后保护区/NVS/原ota_0/内部存储/尾部核验通过，引导日志确认0x620000启动，原b9e4完整保留ota_0；界面版本确认另记真机报告。正式配置关闭诊断，待机电量由用户自行观察，不追加短测或过夜自动任务。发布证据build-dev/release-1.0.11/，部署证据build-dev/formal-1.0.11-20261104/。

## 2026-11-04 外围低功耗b9e4有限真机验证完成，功耗待测

自有锁屏外围事务新增`device_sleep_peripherals`主机用例；`device_async`验证睡眠引脚、暂停确认与显示owner交接，`device_lock_retry`验证外围失败退避及已接受按键，`device_sleep_restore_*`覆盖触摸恢复等待窗口的卡/PGOOD/未知IRQ。统一入口仍为`python tools/dev.py host`；定向可用`ctest --test-dir build-host -R 'device_sleep|device_async|device_lock_retry' --output-on-failure`。真实控制器的TXT/EPUB各16轮检查帧、位置和池释放，硬件由软件port替代。用户本批已授权并完成SDK6.1/defaults+wake-diag/SIZE reconfigure/build/size及配置/源码核对；验证镜像b9e4c7ae/1.0.10-diag，5439120B，OTA余13.5475%，已写ota_0/0x20000并实际启动。16MiB备份、应用整体验证、选择前后保护区/NVS/原403完整ota_1/内部存储/目标尾部核验通过。29个睡眠GPIO配置返回成功，PMU/触摸/TF/内部挂载和首页呈现通过；电池手动锁屏285次与USB自动锁屏370次睡眠均成功，held/失败/重试0；用户确认原页、单键与触摸恢复正常。实际电流与过夜续航待测，自动轮热恢复时延未捕获。证据build-dev/peripheral-sleep-20261104/；旧403监控已核身份停止，设备只在刷入后启动复位一次；当前改由无复位monitor_reopen.py持有COM3（owner64676/wrapper57000），保持被动记录，不并开串口或发送PNT。USB日志停流需实体拔插恢复，不重启设备。下节403是已保留旧槽的历史验证。

## 2026-11-04 held-irq修复403已构建刷入，两轮真实睡眠/热恢复确认

本批用户授权构建刷入的403be168ce/1.0.10-diag已完成SDK6.1/defaults+wake-diag/SIZE构建、配置/镜像检查、16MiB备份、备用ota_1写入与整应用/保护区/旧ota_0/内部存储核验，以及实际启动/PMU/VCOM/首页确认。5436400B、OTA余13.59075%，原260完整留ota_0。真实自动锁屏/浅睡保留，测试控制台、禁自动锁屏与禁浅睡关闭；同源主机109/109不重复累计，已有SDK睡眠API弃用警告保持。

403两轮电池验证：199/815次调用均全成功，平均495.892/495.640ms；held/timer_only/失败/重试均0，continuity1/warm0，正文热恢复2879/2717ms。自动轮用户确认单次短按恢复原页、无异常。一次重连trace损坏，解析器排除后用完整重复记录匹配，原始日志不修补。证据build-dev/held-irq-20261104/的completion.json、first/second-observation.json与device/冻结日志。COM3本批monitor_idle.py保持被动记录，启动含复位，勿重跑/并开或发PNT。实际电流、过夜续航与长期按键可靠性仍待验；下面260数据是修复前历史基线。

### 260修复前基线（历史）

11月2日冻结的SDK6.1/defaults+wake-diag/SIZE镜像26011ce65于11月4日沿原授权刷入。没有新改产品源或重建同一镜像；源摘要、既有ASan/UBSan70/70及配置一致。真实自动锁屏/浅睡开启，测试控制台与禁自动锁屏/禁真实浅睡关闭；5436304B、OTA余13.5923%。16MiB备份、整应用、保护区/NVS/原槽/内部存储核验与ota_0实际启动通过，b999完整保留ota_1。

首轮电池供电观察由用户确认自行锁屏、接USB前恢复正文，电量94%；日志锁屏19分11.561秒，2221次成功、0失败，平均496.921ms，成功调用占适配器等待96.012%（含进出开销），正文冷恢复9829ms/held-irq。第二轮实际锁屏41分17.277秒，4785次成功/0失败，平均496.896ms、等待占比96.071%，正文冷恢复9785ms/held-irq，用户确认一次电源短按恢复。第二轮锁屏触发方式未单独确认；电流、过夜掉电、快速恢复与长期按键可靠性未验收。USB重连有一条损坏的wake trace，解析器排除并使用随后完整记录，不修补原始日志。

刷写与冻结实测在忽略的build-dev/sleep-power-20261102/guard/，本次审查/首轮确认在build-dev/standby-audit-20261104/；后续缺口见[开发指南](DEVELOPMENT_PLAN.md)。当时COM3由guard/monitor_idle.py持有，现已按身份停止并切换到403监控；不要重跑旧脚本。PC模拟器重开曾遇Docker API500，本轮没有共享源码变化，不以PC结果当功耗证据。

## 2026-11-02 睡眠失败重试源码验证

最终主机ASan/UBSan定向59/59；一个原创演示TXT和一个用户EPUB各16轮真实控制器锁屏/恢复，检查完整帧、位置和池关闭归零，共32轮，原件摘要保持。冻住的旧睡眠适配器在持续低及快速GPIO唤醒反例失败，新适配器通过；旧控制器缺少失败重试入口。假时钟和硬件替身只是逻辑验证，不是设备低功耗测量。原始日志、旧源/最终源及completion.json在忽略的`build-dev/sleep-power-20261102/`。本批未SDK构建、刷机、复位或发布，设备仍d77、COM3 owner8040保持。

新增`device_lock_retry`执行实际控制函数，覆盖退避期限、输入优先、屏障失败、产品/会话锁、恢复前持锁及失败连续性锁存。睡眠适配器增加stuck_irq/irq_clears/irq_storm；前两者同测真实睡眠调用与诊断轮询，irq_storm只测真实调用。重建主机不等于SDK构建；新固件需用户本批确认后执行`tools/dev.py firmware-wake-diag`同一SDK6.1流程，并检查新增Lock power/Sleep result记录。

## 2026-11-02 后台空检查与频率驻留验证版

同源主机沿`tools/dev.py host`的CMake+ASan/UBSan流程，最终定向17/17；增加诊断计数、SDK驻留输出后分别复跑同一17项通过，不累加。Release SDL4/4及可见窗口检查保持，冻结旧控制器被重复IO、首页/阅读锁门三类回归拒绝。受控20/260ms只是逻辑判据；模拟器不代表面板或电流。

用户授权本批构建刷入，SDK6.1/defaults+wake-diag/SIZE的reconfigure/build/size及实际配置核验通过。初次a475镜像完成首页/阅读各约130秒的固定探测计数和产品锁释放观察；普通任务瞬时240MHz受RTOS活动锁影响，随后启用wake-diag专用`PM_PROFILING`，按SDK模式驻留累计值的区间差确认实际80MHz。最终1.0.10-diag/ELF`d77ee9925`，5433504B，OTA余857952B（13.6368%），写入ota_0/0x20000。

最终镜像USB连接下稳定区间：首页290.8秒、80MHz占76.5%；阅读100.4秒、80MHz占75.9%。对应区间身份stat/hint保持不变，产品锁0、空轮100；剩余240MHz包含运行任务与诊断开销。此为调频及调度实测，不是电流或续航测量。两次16MiB备份、整镜像和选择前后保护区/原活动槽/内部存储检查通过；a475保留ota_1，7203及更早镜像字节在备份。未发布。

证据在忽略的`build-dev/idle-power-20261102/`，最终SDK/镜像/PM原始记录在`pm-profile/`。COM3/TCP47821由该子目录monitor_idle.py单独持有，无PNT控制台；启动含HardReset，勿重跑或并开串口。主机重连未修复初次日志暂停，实体USB拔插后已恢复；用户确认阅读交互正常，后续日志连续。可见Release模拟器已重新打开供观察，共享源未再变。

## 2026-11-02 充电图标唤醒验证版

用户本批已授权构建刷入。沿`tools/dev.py firmware-wake-diag`同一SDK6.1/defaults+wake-diag/SIZE流程复用build-wake-diag，明确reconfigure并核验实际配置和生成头；测试控制台/禁自动锁屏/禁锁屏浅睡关闭，真实自动锁屏与浅睡保留。1.0.10-diag/ELF7203d6d2d，5431296B、OTA余860160B（13.671875%）。16MiB备份与备用ota_0写入/整应用/保护区/旧ota_1及内部存储核验通过，启动、PMU/VCOM和首页确认；用户确认插拔后图标变化正常；充满、电流和长期续航未验，未发布。

证据`build-dev/charging-20261102/`；COM3/TCP47821当前由本批monitor_wake.py持有，启动含一次HardReset，勿重跑或并开串口。无PNT控制台，不能用version/status/shot轮询；只读tail/wait可采集日志。睡眠会使USB暂不可用，实体键唤醒；串口与主机结果不代表电流或续航。可见Release模拟器保持最终内部闪电样式。

## 1.0.10正式发布构建（2026-10-30）

用户已授权推送发布，正式固件源`6a8ed35d15a1d91be730ad6107e08a3a3197a5ed`；build-board与build-ci-s3分别从sdkconfig.defaults/ci重新生成配置，PN_DIAG_IMAGE=OFF、SIZE+热路径O2、产品自动锁屏/睡眠、原公钥、USB共存及TLS PSRAM策略核验通过，诊断/控制台/PROFILE关闭。板级5399440B/SHA `8747fab12322bb5d091f5e5ca5e9da311ba06295d14095a2457d33a92408eb6a`、槽余14.178%；CI5396256B/余14.229%。完整安装显式复用1.0.5已资格引导，不以本机新编译引导替代签名链。

同源最终主机315/315、SDL54/54、工具58/58、网页15/15、Node25/25与Python18/18安装器全部通过；源码远程CI41028120607四项全绿。三ZIP、签名、公钥连续性、包内逐字节/摘要及离线HTTP九镜像核验通过，过程在忽略目录`build-dev/release-1.0.10/`。可见Release窗口已重建重启，当前正式镜像未刷设备，仍保留下节97d9诊断监控及原阅读位置。以下各“未发布”是诊断阶段历史状态；其源码已纳入1.0.10，诊断镜像不作为正式分发物或正式硬件验收。

## 2026-10-30 完整链97d9诊断的当前设备

用户本批已授权，沿SDK6.1/defaults+diag/SIZE构建刷入`97d9c4bea`并完成20次绍宋翻页及6次退出；固件5444048B、槽余13.4692%，冻结2671源及镜像/配置/分区、备份/核验记录在`build-dev/chain-ledger-20261030/`。复用`build-dev/page-turn-20261030/firmware`现在为97d9，不再代表0917原件。新应用在ota_1，原0917完整保留ota_0；更早3b640字节在本次全备份中。没有新产品源码改动、提交/推送或发布。

当前COM3/TCP47821使用本批`monitor_diag.py`，实际进程身份见本地交接；它启动时含HardReset，不要并开COM3或重跑脚本。源码阶段`monitor_resume.py`已停，原串口日志保留为device/pre-flash-0917.log；新serial.log继续追加。version/status、VCOM及真实首页确认，原书/偏好核对恢复。保持可见模拟器，源码无新变化无需再次重建。

新链计时读取366ms、SHA三段合57ms、记录校验139ms，合583ms；首次准备尚无稳定改善，另有一次退出同步长尾。完整数据与计时边界见[真机报告](READING_DEVICE_TEST_REPORT.md)，不以主机186→116次字体读取替代实卡收益。软件41/41、SDL6/6沿同源冻结验证；诊断仍暂停自动锁屏/锁屏浅睡，仅用于持续监控。

## 2026-10-30 完整链账本与字体供数窗源码阶段记录

本批过程保留在忽略目录`build-dev/chain-ledger-20261030/`；产品源码对0917冻结的2671份文件只改页表主文件/两份inc、文件字体源和XHTML任务inc共5份。`completion.json`/`final-source/`冻结9份产品与测试源，`before/`保留对应运行镜像源码，未构建新SDK固件或刷入。主机沿同一CMake/ASan/UBSan流程复用`build-dev/image-turn-fix-20261030/host`，该目录现为本批新二进制，不能作为0917原件。主机单轮41/41在`test-final.log`，完整输出`test-final-detail.log`；额外诊断输出核对4项不与41相加。SDL6/6在`sdl-test.log`，Release模拟器已重建重启可见窗口。

页表测试用可控时钟分别延长真实fread/fseek和独立摘要oracle接口，确认账本分项互斥，昂贵日志回调不进入已结束测量，原短读/损坏/取消/断写及合并测试保持；首个顺读块内取消另断言只有一个父事件，不输出七项账本。字体源新增正序/前插相邻窗、间隙、2048次可复跑混合窗口/EOF轨迹；顺序文件测试覆盖合并短读和定位失败撤回。`glyph_warm`核对四事件排版诊断不再使用0微秒标记，假时钟数值不是性能数据；真实字体对照仍逐请求核对度量及完整像素。

原owner32280检查时已退出，恢复监控使用本批`monitor_resume.py`（原Session，不附加HardReset），COM3/TCP47821；当前进程身份见本地交接。version/status已核对仍0917e044a、首页、相同事件计数，日志继续写本批`device/serial.log`；旧不可变实测快照保持。勿同时打开COM3或重跑含HardReset的旧monitor.py。

## 2026-10-30 绍宋0917诊断的当前设备

本批获授权后按同一SDK6.1/defaults+diag/SIZE流程增量构建，冻结2671源、bin/elf/sdkconfig/分区到`build-dev/shaosong-first-next-20261030/`；复用的`build-dev/page-turn-20261030/firmware`现在是0917构建，不再代表旧3b640/5dc原件。bin5442000B、ELF0917e044a已写备用ota_0，回退3b640保留ota_1；229fa自动锁屏原件在本次全备份及历史冻结文件中。当前COM3/TCP47821监控脚本为本批monitor.py，日志device/serial.log，进程身份见本地交接；启用串口测试/阶段计时，暂停诊断期自动锁屏/锁屏浅睡，未发布。

本批未增加产品代码，沿源码阶段29/29与SDL6/6验证，额外完成20次真实设备确认翻页及6次退出。首次未就绪前翻和成功索引绑定数据见[报告](READING_DEVICE_TEST_REPORT.md)。忙时退出仍须核对最终首页回执，不能取generic quiet窗口捕获的前一在途显示。原页、刷新偏好和继续阅读书已核对恢复，保留持续监控；数字帧与串口测量不替代光学/功耗验收。

## 2026-10-30 冷face与追加链回归入口

`glyph_warm`从未建立字宽缓存的真实face开始，核对重复量宽/原质量预热的一次加载、精确像素、来源失效、取消及零额度退路。`page_index_log`核对顺读定位次数、完整CRC/排序/SHA、SDK摘要oracle/准入不足/运行错误，并保留损坏、短读、阶段中断和合并覆盖。`font_identity`及immutable版本固定从tests目录解析夹具，支持任意深度的隔离构建目录；不依赖`build-host`恰好位于根目录下一层。旧路径失败证据保留，修正后重跑本批定向检查。

## 2026-10-30 图文/回翻诊断复测的设备记录（3b640批次）

本批已获构建刷入授权，沿`tools/dev.py firmware-diag`的同一SDK6.1/defaults+diag/SIZE流程增量重建隔离`build-dev/page-turn-20261030/firmware`，冻结本批bin/elf/sdkconfig及2671源摘要到`build-dev/image-turn-fix-20261030/`。不能再把该增量目录当作旧5dc原件；旧镜像有独立冻结副本。新5440992B/ELF3b64086e5已写备用ota_1并经启动核对，原229fa保留ota_0。该批结束时COM3/TCP47821持续监控，历史进程身份见当时交接，日志`device/serial.log`；该版本启用PNT与阶段计时，关闭自动锁屏/锁屏浅睡以持续监控，未发布。

原设备唤醒/重插后才恢复USB，仍须区分连接、备份、写入与启动。60次原书定向翻页、完整/部分预绘、图片缓存及8次退出记录见[报告](READING_DEVICE_TEST_REPORT.md)。忙时generic命令的quiet窗口可能先捕获在途翻页；退出输入延迟必须核对最终首页回执，不能直接用该命令的last_display_ms。显示参考帧只能证明数字像素，不替代光学/功耗验收。软件14/14与SDL6/6沿本批源码验证结果，本次未重跑完整315项。

## 2026-10-30 自动翻页复跑口径

该批使用隔离`build-dev/page-turn-20261030/firmware`，沿SDK6.1、板级defaults叠加sdkconfig.diag并保持SIZE优化（不用旧build-diag遗留PERF），当时产品源摘要与原229fa34f7一致。临时5dc45a0b9经备用槽核验后用于`tools/device_test.py`合成触点、屏下键和截屏；该批结束曾恢复原229fa34f7、关闭测试接口。当前设备已更新为上节3b64086e5，不能沿用旧接口状态。真实浅睡下USB暂不可用时先由用户实体唤醒；本轮还需重插USB才恢复下载连接，不用重复重开串口冒充成功。

定向SDL阅读6/6及普通reader窗口补测1/1通过；真机118次确认翻页、像素比较及快点合并边界详见[真机报告](READING_DEVICE_TEST_REPORT.md)。原始过程保留`build-dev/page-turn-20261030/`，失败断言和连接失败日志不删除；最初“4次快点必须4页”的期待已按既有单导航邮箱策略更正。恢复原槽只更新OTA选择，原应用整槽MD5及选择前后保护区/内部存储核对后确认真实启动，不回滚整分区或覆盖用户数据。计时使用操作内部同一esp_timer或PNT负载差，SDK的`I (timestamp)`前缀不能与负载直接相减。

## 2026-10-30 网格入口与自动锁屏复测

当前娱乐页为3×3图标网格：首行中心为数独(128,408)、推箱子(342,408)、扫雷(556,408)，次行中心为数织(128,648)、象棋残局(342,648)，其余四个空位不可点击。可见入口脚本为`library,tap:460:190`；进入推箱子用`library,tap:460:190,tap:342:408`，扫雷用`library,tap:460:190,tap:556:408`，数织用`library,tap:460:190,tap:128:648,tap:340:890`，象棋残局用`library,tap:460:190,tap:342:648,tap:340:890`（娱乐页键盘`2..6`亦可直达五款游戏）。数织支持单格点按与同行/列拖涂，`F`/`X`切换填涂/叉号，`Z`撤销、`H`提示、`R`重玩、`P`选关、`C`清屏；象棋残局支持点选红子落子或方向键+`Space`，`H`锦囊提示、`Z`悔棋、`R`重摆、`P`选关、`C`清屏。`host`新增`nonogram`、`nonogram_render`、`nonogram_bank`、`xiangqi`、`xiangqi_render`、`xiangqi_bank`，`sdl`新增`nonogram_window`、`xiangqi_window`并扩展`entertainment_window`与`game_exit_window`至五款游戏。以下历史批次的横卡坐标不再适用于当前源码。

产品配置保留5分钟无操作自动锁屏，必要进度/游戏保存成功后才锁定；活动传输、对时及更新写入等沿原排除门。`firmware-diag`仍明确禁用自动锁屏与真实浅睡。本轮使用已有`python tools/dev.py firmware-wake-diag`，保留自动锁屏和真实浅睡、关闭测试控制台，INFO及唤醒记录开启；构建后须检查实际sdkconfig和生成头，不能仅凭defaults判断。串口继续被动记录，USB在浅睡中可能暂停，不用串口power合成操作冒充实体唤醒。证据留在忽略的`build-dev/grid-autolock-20261030/`，不打包发布。

本次SDK6.1 build/size、离线镜像校验和备用ota_0刷入已完成，1.0.9-diag/ELF229fa34f7、5423968B、槽余867488B；启动完整日志确认相同ELF、VCOM=-1600mV及显示成功。host首轮314/315（唯一旧游戏入口测试坐标失败），修正测试后设备/网格/键路由3/3补测、工具58/58与SDL7/7通过；不声称一次完整315/315。可见模拟器保留新网格，真实自动锁屏观察单独登记[真机报告](READING_DEVICE_TEST_REPORT.md)。

## 2026-10-29 封面与图片阅读定向回归

本批主机定向22/22、SDL4/4通过；可选摘要准入收口后另补测6/6，非全系统矩阵；没有新SDK固件构建、刷机或发布。过程及源码证据在忽略的`build-dev/cover-open-20261029/`。主机隔离目录`host/`，SDL隔离目录`sdl/`，沿`tools/dev.py host/sdl`同一CMake/ASan/UBSan流程，构建并行2避免资源争用。原始结果`test-final-2.log`、`sdl-test-final.log`。

新增`source_blocks_digest`以独立软件SHA端口oracle验证相同来源表及原损坏/事务边界；`device_identity`覆盖真实设备端口的16/8KiB余量、交错摘要、失败不改输出与释放（PSA/堆为显式主机替身）。`epub_image_options`用原创PNG和渐进JPEG检查正常/预绘整帧相同、扫描重叠不解码、解码中取消、预绘后原书变化拒绝、图片关闭零探测/解码、逐书重开及恢复；`image_options_window`走真实SDL触摸和跨进程配置。`cover_work_lifecycle`增加阶段内部取消后续跑及完整像素oracle；实际设备调度提取测试保留冻结优先，再检查可见封面优先，修正前源码在新增判据失败。

`pixels/comparison.json`另记录旧`build-host/epub_app_capture`与新捕获器对同一原创PNG/渐进JPEG图片页的831760B完整PGM逐字节一致；这不是实卡或光学验收。`style-options.png`为新设置页的主机帧。可见Release模拟器仍按`tools/run_sim.ps1 -Demo -Script 'library,enter,styles'`入口重建后重启；新固件须按本仓库AGENTS的新批次规则另行确认构建/刷入。

## 2026-10-29 娱乐入口与退出清屏源码批次

娱乐页统一为三张612×208横卡，x36、顶部304/544/784，卡隙不触发。新中心坐标为数独(342,408)、推箱子(342,648)、扫雷(342,888)；从书库先点娱乐(460,190)，再点对应卡片。示例推箱子为`library,tap:460:190,tap:342:648,tap:340:952`，扫雷为`library,tap:460:190,tap:342:888,tap:340:980`。游戏退出及实体中键在可靠保存后共用一次`epd_clear()`加from-white手动深度清屏；保存失败不得退出或清屏。

三枚imagegen入口图标在`assets/games/entry-icons/`，均为64×64四灰阶PNG，分别295/397/309B。安装Pillow后运行`python tools/build_game_entry_icons.py`，从已规范化资源重建共3072B的高位先存2bpp表；不需要重新生成图片。`assets/games/design/`的342×608四灰阶参考图各约7–14KB，不链接固件。实际128px图标由原画布整数放大，无图像解码缓冲。

用户本轮仅要求提交并推送main，硬件暂缺，无新刷机或设备实测；下面56480c8f1/45402e6da记录属于此前独立诊断批次，不用于证明新入口或退出清屏效果。

最终隔离候选host全量313/313、工具Python58/58及网页Node15/15通过。SDL原52项中51项通过，娱乐脚本误把书籍点击改成游戏入口坐标，纠正后该项定向通过；新增game_exit_window单独通过，不相加宣称一次完整53项运行。卡片边界/空隙、三游戏中键/返回的一次清屏、保存失败不清、显示失败重试均有软件断言；PC不测物理残影。 SDK6.1 `firmware-diag` build/size、esptool离线image-info及文档/复用摘要检查通过；本轮软件原始证据保存在忽略目录`build-dev/entertainment-hub-20261029/`。

## 2026-10-29 像素游戏与扫雷软件入口

图标二轮另补扫雷游戏页三档页签的真实SDL点击、同档无刷新、异档取消/确认退出保留原局；核心测试覆盖保存失败和确认暂停计时。数独/推箱子继续逐动作比完整与局部帧，新增人物、工具、箱和方向键的形状检查。审图须启用已有系统字体目录（`--font-dir assets/fonts`，6MiB常规预算），避免用最小内置UI字库的缺字方框评价图标；`--font`只指定正文，不等同界面补字源。二轮同源渲染/日志在忽略的`build-dev/game-icons-20261029/`根下；本轮已刷56480c8f1后的设备帧另放`device-shots/`，汇总`completion.json`。共享目录并行修改时刷入仍检查冻结源与镜像摘要，保留现场改动，不能用新工作树重建覆盖已验证镜像身份。

`host`新增`minesweeper`和`minesweeper_render`：三档共4200组seed/首格组合、精确雷数/首邻域安全、胜负/chord误旗、A/B恢复/同步后报错、坏schema/雷图及位边界拒绝、10小时假时钟锁屏、纯绘制和命中边缘。`sdl`新增`minesweeper_window`，使用真实SDL事件和2MiB池验证三档、跨进程恢复、翻开/插旗模式、取消、锁屏、空闲不重绘与资源归零。旧`sudoku_render`/`sokoban_render`仍逐像素比较局部与完整帧，后者包含新步数/推数。

可见开发先`python tools/dev.py sdl-run`，重建后`docker stop pico-sim`再运行`tools/run_sim.ps1`。娱乐页新扫雷卡命中(342,888)，初次选择档位后点开始(340,980)；脚本为`library,tap:460:190,tap:342:888,tap:340:980`。PC F切换翻开/插旗，R新局确认，1/2/3选择难度，C主动清屏，L锁屏，Enter在选档页开始、游戏中保存退出，Esc保存退出；设备左键返回、中键保存退出、右键切换翻开/插旗。按显示模式直接点棋格，翻开模式点数字执行chord；从娱乐页进入扫雷用触摸卡，原两款三键入口保留。

本机esptool为`build-dev/flash-tools/Scripts/python.exe -m esptool`，5.3.1。用户本批随后授权直接设备触发/截图，最终SDK6.1诊断build/size与image-info通过，45402e6da已写备用ota_0；整片备份/分区与保护区在启动前核对。esptool负责镜像/写入核验，触摸与截图走已有`tools/device_test.py`和固件诊断串口，不使用Computer Use。设备已显示参考的三款游戏截图、三档扫雷与锁屏/退出重开证据在忽略的`build-dev/games-20261029/`，汇总`completion.json`；`device-shots/`为684×1216设备帧。当时保留COM3监控，未做正式构建/发布；后续新批授权仍重新确认。

## 2026-10-29 冻结提交批次与优先级回归

`frozen_idle`用真实TXT/EPUB挂起会话、原缓存事务与完整帧检查后台入口：写租约争用时有步骤上限；批次内新输入立即在下一原步骤取消，后续仍可完成；注入每个原写步2ms时最多推进4步，单步20ms时仅执行该步便让出。关闭诊断后通过独立调度时钟仍按8ms让出，缺少时钟拒绝调用。完成后再次冷开须完整验证并命中，像素逐字节相同，池/租约释放归零。这里的时钟负载只验证调度边界，不是TF耗时；设备与SDL调用相同的批次API。

`device_frozen_schedule`从实际main源码抽取并编译首页/冻结调度分支，检查冻结页先于260ms模拟提示IO、保留800ms安静门/锁定/阅读/输入取消，以及完成后普通轮转恢复。用已刷5cdf源副本运行同一判据会失败；模拟IO不证明268ms全部来自该函数。后台`pn_hot_session_deferred_idle`最多32个原步骤/8ms，退出/切书/锁屏原入口保持；不把可重建索引升级为当前页优先级。新诊断记录慢EMPTY idle及hot.checkpoint.idle以量化实卡差异，旧5cdf的112秒不是本修正的提交耗时。

本批最终定向host13/13、SDL3/3通过，非系统整轮；可见Release模拟器已用最终同源批次代码重建重启。原包完整性、损坏/缺根/错位置、取消、保存与热会话回归保留。原始测试及前后源码见忽略的build-dev/frozen-submit-20261029/，不将重复运行相加计数。

经本批用户明确授权，SDK6.1诊断build/size及镜像checksum/hash通过，实际5531888B、OTA余759568B/12.0730%、ELF732f7c9ec，DIRAM200355/外BSS156540与上批一致。当前16MiB备份逐块/整片核对后只写备用ota_1及0x10000选择扇区seq26，原运行5cdf整ota_0和启动前保护区/数据分区/目标未用尾部保持。启动日志、version/status已确认732f7c9ec，COM3监控继续，未发布。正常首页启动记录42个>=100ms的EMPTY idle.identity样本，中位265.923ms；这是实卡身份空轮证据，冻结提交总时间和命中仍待用户操作。烧录/启动/统计在同目录flash-completion.json，不能把启动当产品验收。

## 2026-10-29 EPUB冻结续读提交回归

`resume_frozen`使用真实全局外置字体偏好触发首显后完整校验，保留旧`.0/.1.pnr`，跨进程推进已保存进度到两个槽之外，再显示两页后立即park。直接解码PNBL进度及两槽包头比较完整原生位置；首页空闲须推进完整校验、写出与最新进度一致的当前槽，保持下一槽原字节不变。检查进度提交、写包开始、内部根提交、TF最终提交顺序及根SHA，随后OPEN/NEXT/PREV完整帧与无续读包解析一致。输入取消后继续成功；预期字体SHA失配时仍保存用户进度，但禁止新帧包并保持旧包不变。夹具是原创书，不是实卡《绍宋》的锚点证据。

诊断镜像的`Position id=...`分组事件显示完整书SHA、槽/主备、章路径、element/offset/run/kind/version/chapter_start；`epub.progress.loaded/confirmed/commit`和`resume.position.wanted/candidate`对应保存/请求/实际候选，`resume.write.begin/root-committed/committed/aborted`对应提交阶段。设备原日志行限制200B，阶段、坐标及UTF-8路径短块共用id，路径带path_offset/path_bytes，不能只读第一行。抽取真实C分支的边界检查验证长路径与最大坐标/计数、id回绕，最长行179B且路径重组一致。candidate仅是头部/布局与位置比较，root-committed也不等于TF包提交完成。软件修正保持原完整来源、包SHA/CRC、逐像素读回及锁屏软预算，不新增画布、缓存额度或面板配置。

本批18项不同的相关host测试最终通过，含冻结提交、来源/完整性/保存、两种文件port的热会话、退出检查点与字体偏好；3项SDL回归通过，可见Release窗口重建重启，非全系统矩阵。冻结的修复前探针对同夹具stored0，修正后stored1，三张完整原始帧SHA一致；耗时只作软件观察。证据在忽略的build-dev/shaosong-resume-20261029/。

经本批用户授权，SDK6.1诊断build/size、镜像checksum/hash通过，最终5531600B、OTA余759856B/12.0776%、ELF5cdf61c44，DIRAM200355/外BSS156540保持。当前16MiB备份逐块及整片MD5核对后，只写备用ota_0/0x20000和0xf000选择扇区seq25；原运行a164630da整ota_1、启动前保护区/数据分区/目标未用尾部保持。启动和version/status已确认1.0.9-diag/5cdf61c44，COM3监控保留。正常首页准备已完整记录绍宋保存锚点，但用户退出/续读和两槽命中仍待复测；不是产品验收，未发布。完整审计见该目录flash-completion.json。

## 2026-10-29 长锁屏恢复定向回归

`device_sleep_*`与`device_sleep_diag_*`用同一原始输入/PMU事件夹具分别编译真实睡眠适配和诊断轮询分支。假时钟推进近10小时并插入27次PMU输入变化，另覆盖未知中断、拔卡再插入、PMU与拔卡同时发生、卡检测读错、PGOOD变化及按键同时拔卡；只有PMU变化保留连续性。`card_presence`检查真实板级读取分支的错误传播。SDK端口为桩，不能代替真实浅睡或功耗验收。

`resume_app`新增TXT/EPUB跨进程锁屏场景：预取页成功呈现成为当前页，必要进度同步后开始并中断可丢当前包事务，冷重开探测预取槽。正常候选须命中，损坏、缺根与不符位置须拒绝，显示失败重试仍按原回执；OPEN/NEXT/PREV完整帧与删除续读包后的正常解析逐字节相同。原完整性、重启、来源替换和图片回归保持。

本批最终主机定向58/58、SDL定向3/3（resume_window/root_navigation_window/reading_stats_window）通过，非系统整轮。可见Release模拟器已重建重启。经本批用户授权，SDK6.1诊断build/size通过，镜像5529984B、OTA余12.1033%，ELF为a164630da6ea9161eeab347aa2755984a3b729f2b5dd5cd9ec7c7ab42b78c7d5。完整16MiB备份分块及整片MD5通过后，只写ota_1及0x10000选择扇区，原运行ota_0与保护区在启动前核对一致；启动及串口version/status已确认1.0.9-diag，COM3持续监控。长锁屏/真实浅睡和功耗仍待验收，不发布。文档、分区及原组件/字体摘要检查通过；原始证据在忽略的build-dev/long-lock-monitor-20261029/。

## 2026-10-28 预绘前缀回归

`page_bitmap`检查绘制前及成功小步后取消保留游标、每个已提交节点只绘制一次；回调自身取消/失败仍废弃候选，半页copy仍为EMPTY且不修改当前帧。`prerender`保留TXT/EPUB模式0–5，新增EPUB模式6/7/8：强制部分预绘、完整字形后输入取消、部分接管后显示失败重试，均对照关闭预绘的完整帧和位置；原低预算、重排/反向、背景/阅读线、失卡覆盖保持。EPUBsteps统计变为逐节点提交，不用于与旧版本直接比较调度耗时。

本批相关host4/4、完整性专项5/5、SDL专项5/5、SDK6.1诊断/CI构建通过，未重跑系统整轮。可见模拟器已用最终源码重建重启并保留。真机仅最终一次对已有60fe511d基线：最新1a08fd2b，两书本轮NEXT均为完整预绘命中；部分前缀分支的软件覆盖不冒充实卡隔离测速，见[报告](READING_DEVICE_TEST_REPORT.md)。

更新：2026-10-28。这里只记录现有可复跑入口；当前实现/未完工作分别见[架构](ARCHITECTURE.md)和[开发指南](DEVELOPMENT_PLAN.md)。固件构建、串口写入与真机验收是不同阶段，默认工具命令不烧录。

## 系统审查回归口径

`epub_image_cache`覆盖混排区域奇偶起点/宽度、四边裁切、区域外半字节/padding保留、底图指纹变化、源校验拒绝、取消和原预算退路。`epub_image_options`使用原创不透明PNG、透明RGBA PNG及渐进JPEG，核对普通/预绘/取消恢复/源变化/隐藏重开/前台OOM后的完整帧，往返图片页要求不重解码或冷开字体；OOM注入在实际绘制完成后返回，防止透明图重试叠加。主机结果不能代替面板、TF或退出响应实测。

`python tools/dev.py host`覆盖主机C/ASan/UBSan、工具Python及网页资源Node检查；`sdl`覆盖真实SDL事件循环，自动回归dummy与开发可见窗口分开；`firmware-diag`/`firmware-ci`分别使用隔离SDKCONFIG，`installer`只测试/生成本地安装站点，`docs`核对链接、原组件摘要和分区。独立构建目录可用于候选，不能在另一轮CTest运行期间重链接同一批二进制。最终结论按完整一次运行与专项补测分别报告，不相加成虚构的一轮全通过。

`blob`新增单次读改写的逐字节断写、读回损坏/I/O、未知版本、分配失败、空载荷/缺失和序号溢出；`recent`以真实文件端口计数，变化更新3读/1写、未变化2读/0写，并保留20条、完整路径、通知和换代检查；`recent_idle`覆盖真实阅读退出后的延后保存。`reading_store`另注入stat/readdir/closedir失败及容量查询时失卡，须在不完整计费时拒绝准入、不清理原文件。这些测试随host运行，不改变设备诊断入口。

本轮确定性20条内存端口探针仅对照正式1.0.8相同存储源码与最终候选，记录I/O、分配和池峰；没有用主机时间代替实卡毫秒数，也没有额外真机开书A/B。诊断日志有扰动、父子阶段可嵌套，普通diag不进入真实锁屏浅睡，均不能用来承诺正式版睡眠/功耗。实际结论见[报告](READING_DEVICE_TEST_REPORT.md)，下一步顺序见[系统审查](DEVELOPMENT_PLAN.md#2026-10-28系统级代码审查与优化顺序)。

`reading_store`用实际文件检查根缺失、CRC损坏、I/O拒绝及成功删除事件，验证先回收帧、当前书结构证明受保护、外部文件不动和16MiB/16KiB上限。`exit_checkpoint`覆盖短读退出后生成结构、临时写租约拒绝后的重试、未配置缓存的空待办、容量不足停止、部分结构事务的切书/普通释放与当前页保存。诊断`Cache file phase=... status=... name=...`只报告实际操作；`.bak`缺失而主根有效是正常首次提交状态，不能判成损坏。没有历史事件的根缺失不能证明删除或从未生成。

`txt_resume_pending`用UTF8/GBK真实文件和已提交续读包检查：完整打开确实命中、跨代trusted首屏不耗尽原书校验、原解析画面一致、后台尾部等长篡改仍拒绝。GBK保留既有流式探测保守拒绝后的完整重开，验证恢复帧一致。`exit_checkpoint`另覆盖前台切书不新生成包、部分事务借帧/租约释放以及必要保存失败重试；默认退出/锁屏检查点用例保持。诊断`resume.miss.*`、`bootstrap.miss.*`和`source.blocks.miss.*`记录实际分支，不新增诊断文件读取；根不可用包含缺失或根校验失败。

分块来源回归：`source_blocks`检查完整表/根、逐字节篡改、短尾块、所有提交中断点、低内存/低空间、fsync失败、取消及失卡。`source_blocks_app_host/immutable`通过真实开书入口检查重启、缺件、损坏、截断、备份、残留tmp、启动包缺失及同大小同mtime原书替换；Python独立核对每块SHA与可信根，比较OPEN/NEXT/PREV全帧，另覆盖多章、超大单章和图片。块表命中后`identity_steps=0`，没有块表仍完整扫描；这里的immutable是设备所有权语义替身，不能当实卡测速。

启动结构缓存回归：`bootstrap_app`使用原创小书、48章/超大单章各57.6万字及图片页，跨进程比较正常解析全帧，覆盖实际缺包/根、损坏/截断、版本、备份及同大小同mtime源替换；Python独立核对完整包SHA。`bootstrap_entry_host/immutable`观察真实ZIP任务次数，命中须为0，跨代或普通主机可在块表认证后按需完整校验原书块；同代完整备忘仍独立；块表缺失则完整复核原书；缺包/坏包须重新建立ZIP任务。`bootstrap_file`逐个中断提交边界，检查全部spine资源字节与CRC、共享配额仅删除自有闲置包、同步失败、取消、拒分配及失卡后不刷新/删除新代暂存；原池归零。它们不是TF或面板实测。

诊断镜像可在首页发`cache 0/1/2`切换正常/缺失/损坏读端注入，以`Bootstrap test fault=`owner回执为准；`bootstrap.hit/load/stored/fault`与`resume.hit`分开计数。此入口不写坏或删除真实缓存，正式镜像编译掉故障端口。主机实际文件故障、真机读端注入、真正重启后的完整来源复核须分开报告；冷开、同代命中、首次NEXT及加载/正文job计时不能混合。

固件采用混合优化：SDKCONFIG默认`CONFIG_COMPILER_OPTIMIZATION_SIZE=y`（`-Os`），根CMake在阅读、字体/排版、XML与图片解码、存储、主控制层及显示/TF热路径上追加`-O2`。以生成的`compile_commands.json`中最后一个优化参数为准，不通过删字体、图片、功能或放宽6MiB槽的10% OTA余量门槛缩包。正式板级与CI均保留WARN/ERROR日志；`sdkconfig.diag`明确恢复INFO及原有测试/计时能力。已有本地SDKCONFIG不会自动被defaults覆盖，切换策略时应同步对应优化和日志choice，随后重建并核对生成配置；板级120MHz与CI80MHz仍隔离。

跨机器重新编译可能改变引导程序字节。继续兼容既有签名OTA链时，完整包使用`python tools/package_upgrade.py --full --qualified-bootloader releases/pico_nano-1.0.5-3c63c46-full`显式复用已资格引导；工具检查旧正式清单的产品/板型/SDK、芯片头、长度及SHA，不覆盖本地编译产物，并在新清单记录引导来源。发布前还须独立验签旧OTA清单，并核对其引导摘要、新完整包引导及新OTA清单三者一致。不能仅凭文件名宣称引导已通过设备资格验证；若要变更引导，必须另做迁移资格测试。

用户明确要求同版本重构建时，将该版本旧包目录保存在`releases/archive/`，当前目录只保留新源码对应的一组包。公开服务保留旧提交后缀的不可变附件；仅稳定名称`PicoNano-ota-manifest.bin`与`SHA256SUMS`需更新。Gitee手动同步可指定`previous_source`（完整旧源码SHA，对应工具`--replace-stable-from`）：先完整校验同版本归档包及OTA公钥连续性，上传新不可变包，旧稳定文件先另名归档并匿名读回，再替换原名；未知冲突、重复名称或归档校验失败仍停止。默认同步与只读核验不允许替换，也不删除其他版本。已安装同版本旧构建的设备不会因版本相等获得OTA升级，需使用USB更新。

续读包回归为`resume_app`（独立进程重启、A/B换书、缺包/根、损坏/截断、显示失败重试、时间/字号/字重/背景变化及图片完整帧）和`resume_file`（三类无损像素、全部提交边界中断、可信SHA、空间不足、同步失败、取消/失卡与自有配额清理）。`resume_window`驱动真实SDL事件循环，核对开书/NEXT/PREV完整画面、跨进程命中和删包回退；自动回归使用dummy，开发仍须重建并保留可见窗口。三者分别随`python tools/dev.py host`/`sdl`运行。

`resume_switch`与`resume_switch_large`在同一进程、同一个6MiB池和介质中执行A→B→A→B，实际park/drop单个热会话；分别使用原创小书与48章/超大单章各57.6万字的书，不能称作真实《绍宋》《明颂》。覆盖完整保存、当前包写出部分行后取消、下一包取消、下一页未预热时先存当前包，核对重开命中、退出/恢复完整像素和位置、首次NEXT及释放归零。`PN_SWITCH_EVIDENCE`可保存原始计时/帧摘要；时间排除截图写盘，但仍是主机软件观察，不包含TF/面板。真实睡眠诊断另输出`resume.stored/hit/load`事件，不逐行打印写包，正式配置不增加这些日志。

续读快速入口回归增加NEXT后的立即PREV，核对原当前包回翻全帧及真实索引绑定次数；完整命中时不以延后到PREV绑定索引冒充优化。`epub_reader_session`验证回翻仅接受精确已确认历史及相邻下一页锚点，失败回执保持位置/历史。`resume_app`的EPUB完整序列现在包括OPEN、NEXT、PREV三次包命中，TXT保持原RAM回翻；坏包、缺文件与设置变化仍逐完整帧对照。

快速入口回归另以链接器观察真实`pn_page_index_open`次数，续读首屏命中须为0；`resume_app`通过`PN_RESUME_ENTRY=1`覆盖显式未显示候选、缺包/坏包、设置变化和失败重试。`reopen_entry_host/immutable`用原创实际书源核对完整SHA证明复用、错误expected拒绝及换代后重新完整复核，PC仍不复用证明。诊断`epub.open.source-memo`只表示本次命中原完整证明；`resume.sources/decode`分出来源复核与包解码时间，父子阶段有嵌套，不能相加当总耗时。

最终性能对照使用独立冻结的当前正式版本与最终候选，保持同配置、同输入和状态；报告只汇总可操作开书、首次NEXT、完整帧和池峰。现有`test_local_resume.py`、`test_resume_window.py`为可选历史观察器，不在每次开发默认执行，也不把不同旧提交逐一拿来A/B。两种观察器分别包含/排除截图写盘，必须标明计时边界，软件结果不代表TF或面板。

`catalog_index`与`catalog_mount`增加stdio定位计数及逐次故障注入：首屏不探读页外记录、同页/搜索顺序读，仍用独立目录扫描核对首屏、倒序、字母与搜索；三次定位任一步失败不得发布半页，之后可重建且原READ租约有效。定位次数是软件端口计数，不代表TF事务或耗时。

## EPUB连续NEXT工作量回归

锁屏变慢诊断：`device_sleep_long_timer`以假时钟推进4小时的500ms定时复核，时间本身不使介质连续性失效；原非电源IRQ仍拒绝热恢复并保留首次原因。`device_lock_validate`的16轮覆盖2秒/5分钟/4小时同一阅读对象、完整帧/位置及显示失败重试，另外保留疑似换卡时的冷重开。它替换硬件端口，不是实际等待、SD或功耗测试。产品WARN日志`Reader wake cold fallback`区分无挂起页与连续性/挂载条件，`reason`是失去证明的原因而非确认拔卡；INFO热恢复日志带回执耗时。用户故障仍需真机日志对应，不能把来源保护直接移除。

用户已确认“解锁后出现封面加载，再恢复正文”，说明确实进入重新开书分支。可用`python tools/dev.py firmware-wake-diag`构建`build-wake-diag/pico_nano.bin`（`1.0.6-diag`），独立SDKCONFIG叠加`sdkconfig.wake-diag`：保留真实锁屏浅睡及5分钟自动锁屏，INFO日志开启，逐字阶段计时/串口控制台关闭。普通`firmware-diag`仍用于串口自动化，会用轮询代替锁屏浅睡，不能混作这项故障的硬件复测。

唤醒诊断的`PN_WAKE_TRACE`只在专用配置启用：product owner保存固定RAM快照，恢复入口最早2秒后每3秒重播一次`Reader wake trace`，最多5条，繁忙时后延。原生USB真实浅睡后可能仍无法恢复串口，本轮已出现证据中断，不能以“没有日志”判定CPU是否运行。诊断另在内部`/data/progress/wake-diag.a/b`保存少数阶段，沿原A/B CRC/同步/完整读回，两槽最多552B、保留64KiB余量；不创建目录、格式化或访问TF/NVS，写入失败不改变阅读回退。重启后以`Reader wake saved`输出上一条有效记录，最多5次；最新槽损坏可回退旧槽，旧阶段只说明最后可靠记录，不能当作异常堆栈。串口和Flash同步均扰动时间，不能把诊断耗时当正式性能或功耗。

记录`locked_ms`、`retained`、`continuity`、`reason`、`sd/present/mounted`、`warm/warm_ms`以及`start_ms/ready_ms`；`warm=-1`表示未执行热恢复，`0`表示成功，其余为原状态码。`retained=0`排查锁屏前菜单/关闭路径；`continuity=0`及reason排查保守介质失效；`sd`非零或mounted=0排查底层挂载。持久载荷`wake-v1`包含阶段、入口/正文回执/等待时间，flags位0..4依次为slept/retained/continuity/present/mounted。先开始串口采集，再按物理键锁屏/等待/解锁，保留正文后15秒；失联后恢复设备并重新采集启动记录。该入口只编译，不自动刷写或发布；部署先核对实际分区及回退镜像，不使用固定偏移盲写。

`opening_legacy`与`opening_frozen`使用原创EPUB及完整校验的封面，按正常/失卡/重挂载同序列逐帧比较；旧查询模式出现正式/默认/正式，新展示快照三帧逐字节一致，正常首帧与旧模式一致。另验证缺文件、换目标、可选申请失败及取消；冻结的是展示，不代替书籍校验。设备与SDL均调用同一实现；主机条件不等于真实卡、USB或面板验收。

字体去重使用主机/固件同一`embed_font_view.py`生成视图，构建目录的`pn_font_view.json`记录原始SHA、私有字节、片段数及数据节省。`font_storage_generator`验证原TTF完整重建、确定性和坏输入拒绝；`font_blob`验证跨库读取、EOF及坏段边界；`font_storage_validate <原UI.ttf>`验证全字节、10万次随机读取、多字号绘制哈希及池峰。旧提交加入同一观察器并以`PN_FONT_STORAGE_BASELINE`编译后先冻结旧可执行文件，当前版本默认走共享视图；该旧观察模式只用于旧源码，不能用新源码假冒旧基线。端到端旧新对照可复用`test_resume_window.py`第三参数传入冻结的旧SDL，原TTF与全部字体许可证清单不变。

1.0.6后的小范围缓存交接回归：`cover_preview_host`/`cover_preview_immutable`用实际PNG/PNCV核对像素及元数据、来源替换、CACHE_WRITE、换卡、USB、取消与缺文件；常规PC仍stat，设备不可变源契约下常驻命中零stat、零新分配。`page_bitmap`覆盖原生整帧、带填充行和取消不写当前帧；`pn_reading_copy_bench`只计连续缓存拷贝，不含解析/TF/面板。旧新对比应先用同一观察器冻结旧可执行文件，再交替固定CPU多轮测量；微阶段比例不能称为整次开书/NEXT提升。

`epub_long_chapter`核对120次NEXT、40次PREV的全部161帧与同步流式基线一致，并限制单页小步数，防止已验证缓存前文逐字重扫。`resume_turns`覆盖0/1/16/64步扫描重叠、一次导航最多一次续读包探测，以及原创大章第80页热开后连续NEXT；后台索引分别停在0/1/32/500步后由NEXT接管，直接连翻8帧、回翻再连翻9帧逐字节比较，关闭池归零。`product_open_loop`另从真实异步邮箱交替投递15次点击/右键NEXT。

真机复测沿用失败书籍和原续读位置，不清缓存；保留每5秒`Reader NEXT waiting`的`steps`与`phase`，并记录首次/第二次NEXT显示回执、PREV及重开归位画面。主机有界工作量通过不能代替原失败真机验收。

## 冷恢复与退出收口回归

`opening_feedback`编译真实设备main和原文件/显示桩，使用8MiB资源EPUB与完整外置系统字体：第一加载帧前不得读取外置字体，来源阶段不得绑定字体/发布正文；覆盖取消后继续、热唤醒直回正文、冷唤醒仅一张加载页、异步挂载取消/重试不重启探测和挂载失败解除输入门。原`opening_frozen`增加失效介质下仅复制RAM展示、不取得租约及同次显示固定检查。`device_sleep_long_timer`仍覆盖四小时定时复核不使连续性自动过期；未知共享中断、PMU失败等仍保守回退。

诊断观察新增`epub.open.feedback`（早期反馈准备/扫描，可嵌套原书准备）、`Reader wake feedback`（唤醒到反馈回执）及睡眠退出事件汇总。与请求到正文、首次NEXT分别报告；不把Flash加载页提前当成完整冷开耗时下降。最终对照只使用正式1.0.7与最终候选，资料在忽略的`build-dev/open-feedback-final/`；真实TF/睡眠/面板测试继续暂停，由用户安排。

`exit_checkpoint`使用真实TXT/EPUB应用检查无正文空闲等待时的冻结收口、立即释放及挂起收口，只有当前页0槽，重开完整像素一致、退出归零；覆盖CACHE_WRITE争用和恢复正文前取消借帧。`identity_memo_host/immutable`检查后台完整扫描才发布证明、部分扫描不授予证明、最近两书调度去重、WRITE/换代失效及相同元数据不重复落盘。`identity_takeover`编译真实设备main，覆盖已知最近书仍启动完整复核、同任务接管和介质换代重试。`device_identity`检查32KiB/4KiB路径完整SHA一致、4ms软预算、外部栈、批次中途取消后游标准确及错误释放；PSA/DMA是显式替身，不能当硬件SHA测速。

SDL `cold_open_window`检查独立进程正常封面开书、续读完整帧、校验中NEXT不推进、缺包/坏包回退和原书改变拒绝；不再有非交互快照。`race-open-next:<ms>`只为输入竞争注入，不等待被正确丢弃的NEXT回执。用`PN_COLD_OPEN_EVIDENCE=<新目录>`运行`python simulator/test_cold_open_window.py <pn_sim>`保留夹具/日志/PGM；200ms模拟呈现延时不是面板计时。外置字体验证由原`resume_window`覆盖。

性能只保留最终代码对当前正式1.0.7源码f9e8c388e06ad25a90fb46b33d8259b8af670d75的对照；不把中间开发提交当基线或重复跑大矩阵。最终原始资料存忽略的`build-dev/ready-open-final/`，汇总见现有真机报告中的软件部分。开发仍须重建并保留可见窗口；硬件测试暂停，不自动刷写或连接串口。

## 推箱子的软件回归

`python tools/dev.py host`包含 `sokoban`（90关完整解法、128步撤销、溢出/无效触摸、保存/重开、实际同步后返错的提交不确定性、坏槽回退与未知版本保护）、`sokoban_render`（每次走路/推箱/撤销/重做的局部与全绘逐像素核对）、`sokoban_bank`（90关重新求最优推数）和 `blob_bounded`（1305个逐字节断写位置、完整CRC、超长槽/I/O/分配失败）。`device_management`覆盖无TF路由、64次走路不触发管理清屏、锁屏屏障与中键退出的一次原表GC16回执。面板接口在此为桩，不能作为光学验收。

`python tools/dev.py sdl`包含 `sokoban_window`：2MiB池、触摸走路/推箱/撤销、跨进程恢复、锁屏、取消确认、手动清屏与空闲不重绘。先运行 `python tools/dev.py sdl-run`，再用可见模拟器从娱乐（460,190）点推箱子（342,648），首次在选择页点开始（340,952）。方向键移动，Z/Backspace撤销，R重玩确认，P选关确认，C清屏，L锁屏，Esc或游戏中的Enter可靠保存并退出；选择页Enter开始。设备娱乐页右键进入推箱子，游戏左键/中键保存退出、右键撤销，移动主要用触摸/滑动。存档位于 `--state-dir/sokoban.a|b`，不修改数独文件。直接演示脚本 `library,tap:460:190,tap:342:648,tap:340:952`；恢复已有局时省略开始点击。

原始测量在忽略的 `build-dev/sokoban/`。板级编译仅核对链接/体积，不刷机或自动发布；固件增量应与冻结的同配置1.0.7正式构建比较。题库离线重建入口见[题库说明](../assets/sokoban/README.md)。

## 娱乐与数独的软件回归

开书长标题由`loading`覆盖：逐行居中、36/32px与三行上限、可选作者重排、完整封面像素、内置缺图退路、超长中文/无空格英文/中英混排、元数据UTF8截半及845B文件名。`PN_LOADING_PREVIEW=<已存在目录>`额外导出loading-4..7的长标题PGM；仅显示副本裁切，原名/元数据保持。

2026-10-25游戏页紧凑布局：棋盘(36,144)，68px单格；常用工具两排（撤销/擦除/笔记、检查/提示/新局），坐标中心分别(134/342/550,802/874)；数字键3×3，中心(134/342/550,960/1052/1144)，196×84px。顶部(588,72)重玩，(80,72)返回。检查/提示不进入菜单，原题与填写同时显示，用字重/大小和填写下划线区分，无切换标签。新局和重玩保留清空确认。

`device_management`覆盖64次填写跨越旧区域/整屏维护阈值而不触发GC16，保存失败不退出，成功退出一次完整原表GC16；这是驱动桩回执，不是面板残影测试。`sudoku_render`仍逐像素比较局部与整绘，另检查填写标记；`sudoku_window`按新坐标覆盖恢复、取消与直接检查/提示。开书静态页由`loading`验证封面原生像素、缺图/长标题和phase兼容调用的静态一致，`cover`/`cover_work`覆盖新preview接口的常驻/PNCV、分配失败和缺失回退。

题库入门分级v2复跑：`python -m unittest discover -s assets/sudoku -p test_sudoku_bank.py`及`python assets/sudoku/verify_delivery.py`（Python需Pillow）。检查全部1200题产品分档、独立精确覆盖唯一解、每步证明与二进制往返；简单档还核对44–50已知数、纯裸单、开局至少8个入口及每行/列/宫至少3个已知数。`python assets/sudoku/sudoku_bank.py --per-tier 300 --seed 20261024 --workers 4`重新筛选已有题库/检查点，再补齐，不自动接受旧简单题。

`sudoku_window`另构造旧schema1棋局和题库归属不匹配的schema2棋局，验证跨进程恢复的填写、笔记、撤销、题面和用时不丢；明确新开简单题后才清旧已玩位图，按新档位选题。升级后继续旧简单局不会自动变容易，需要选择新棋局。

`resume_turns`覆盖续读后继续越过两张持久帧、分步NEXT与扫描重叠，`product_open_loop`从实际设备邮箱投递点击和右键NEXT，`epub_long_chapter`将分步路径与同步流式基线逐帧比较。真机卡页需采集固件构建号及`Reader action=`、`Reader result=`、`Reader NEXT waiting`日志；主机通过不能作为该故障已修复的结论。

`sudoku`验证无周期动画、存档与故障恢复；`sudoku_render`逐像素比较变化格更新与完整重画，覆盖选格、填数、笔记、撤销、连续事件累计和显示失败失效。`sudoku_window`静置32秒跨过原动画与自动保存期限，确认只有一张成功游戏帧。`device_management`检查重复输入不呈现、成功自动保存不重画和失败锁屏屏障。`ui.sudoku.render`记录绘制阶段，不包含面板扫描，不能称为真机输入响应耗时。

`python tools/dev.py host`包含`sudoku`（全部1200题唯一解、题库循环、存档恢复、撤销满载、同步失败/分配失败及坏档保护）与`device_management`（产品路由无TF、输入、锁屏保存屏障、恢复）。`python tools/dev.py sdl`包含`entertainment_window`、`sudoku_window`，覆盖分类、空书库、2MiB预算、跨进程笔记/撤销恢复、锁屏计时、确认取消、拖出取消和15轮进出归零。自动回归用dummy，开发仍须重建并保留可见窗口。

可见模拟器从书库点“娱乐”（460,190）再点数独（342,408）；初次选择难度后点“开始游戏”（340,1040），之后自动恢复存档。游戏操作均有直接触摸入口。PC方向键选格，1–9填数，N笔记，Z撤销，Backspace擦除，Enter保存后退出到娱乐页，Esc返回，L锁屏/唤醒；设备左键返回、中键保存后直接退出、右键下格，开始/换局使用触摸按钮。提交失败不能用中键绕过保存屏障。

首次演示脚本`library,tap:460:190,tap:342:408,tap:340:1040,wait:1000`；恢复演示省略开始按钮点击。`window-close`正常保存后关闭，`back`/`quit`均为Esc只返回上层。主机存档位于`--state-dir/sudoku.a/b`，设备位于内部`/data/progress`，不放TF缓存目录。固件静态占用用`python tools/dev.py firmware-board`的size及实际bin长度评估；不以PC池、PNG大小或CI配置替代真机水位。原始本机测量保留忽略的`build-dev/sudoku/`。

## 整书索引的软件回归

连续编译回归：`index_replay`用独立出版物的原4事件分页逐页比较连续任务的文字/图片节点、全部位置、度量和坐标，并在接续期间注入取消与失卡；`index_large_resume`生成原创单章100万字，检查中断续建与一次完成的全部页边界/首屏、池归零及工作步数，防旧窗口占满额度后的逐页小块解析退化。正常主机入口包含两项。

大书对照沿用下述`test_local_book_index.py`，默认480章×6000字；`--chapters 1 --chars 2880000 --resume-after 3000`测试同等总字数的超大单章。`PN_INDEX_PROFILE=1`将阶段累计/最大小步和次数写入日志及报告`phases`，与关闭诊断的多轮耗时分开报告；阶段存在嵌套，不求和。基线必须是改动前冻结的独立程序，同一轮完整逻辑页表与首屏逐字节比较，不能只比较页数。

`page_index_log`检查新链首次创建及v2续写的逐阶段中断、同步失败、4KiB读后取消/17B短读、未确认尾部、跨块历史/同键覆盖、篡改旧块并重算CRC、低空间、缺文件/缺可信根重建；新增缓存按变化槽追加，合并另覆盖逐阶段中断、两次同步失败、短读/取消、篡改源及重算暂存CRC拒绝、备份恢复、分配失败、1600次覆盖/重复压实和未完成链接近1024块上限；128KiB测试池不变。可选块目录分配失败时继续查询，并比较目录与回扫的seek次数。这些是文件端口故障检查，不是FAT物理掉电结果。

观察器支持PNPL v3：Python独立验证块CRC、链SHA与内部根，再导出规范化v2逻辑表，逐字节对照全部边界及完成游标；存储文件SHA另列，不能把不同存储格式称作原始文件相同。`--resume-after 3000`追加未显示候选中断/重开检查；`--migrate-baseline`在旧程序已建立的同一份缓存上调用新程序真实空闲维护入口，另外检查压实后的完整表与画面一致，不混入冷建统计；将`--chapters 480`改为`960`可观察书长翻倍的IO增长。完整字形覆盖对照可用仓库`assets/fonts/HarmonyOS_Sans_SC_Regular.ttf`；默认压力文本的4096个字均在该字体中。

`index_replay`将原4事件小步作为逐页oracle，核对混排/图片/实体/长段落的节点、源位置、事件序号、度量与段落坐标，并检查取消、坏源尾部和失卡。索引可单独调用32事件小步，普通翻页预算不变；TF专项另覆盖17字节摘要短读、读后取消重试，以及载入后篡改且重算CRC仍不得经合并变成可信表。

性能观察器`pn_index_bench`随host构建生成。在同一Linux/Docker环境可运行`python3 tools/test_local_book_index.py --binary build-host/pn_index_bench --font assets/fonts/read-pico-ui.ttf --output build-dev/index-bench`：默认生成原创480章、288万字压力书；可传`--book`换成实际EPUB、`--font`换实际字体、`--baseline`指定独立冻结的旧观察器。工具复制原件到临时目录，独立冷建，要求整表及首屏SHA、总页数一致、原件SHA保持、池归零。记录核心耗时、逻辑读写/seek、路径检查及小步数，均非设备TF/面板/产品让出耗时；正式性能对照应先以单独Release目录仅构建`pn_index_bench`，关闭sanitizer，不能将ASan与Release时间混比。

诊断固件的`Whole-book index batches/steps/work_us/max_batch_us`汇总开书等待模式的批次工作，和既有`elapsed_ms`配合区分批次内外成本；批次外还含UI/推屏/输入职责，不能全称睡眠。后台索引另使用`idle.index`标签。此处只提供观测点，不代表本轮已构建刷入或测得真机结果。

`book_index`覆盖TXT超过512项的连续编译、256页提交后重开续建、EPUB跨资源、完成表复用、预览取消及确认排版的新旧变体，核对首屏完整像素与释放归零。`font_cache`检查大字宽工作集的度量一致、重复轮廓加载下降及申请失败保留小表；`index_cursor`检查小/满窗口游标查询成本不随边界数线性增长、满窗口256页连续候选、持久游标保留、未提交窗口淘汰后的游标回退和拒绝陈旧完成提交；`device_index_background`/`device_index_wait`使用真实产品控制层检查先正文/先索引顺序。`settings_ui`检查开关持久与忙时拒写，SDL的`book_index_window`检查可取消等待、暖开复用及后台顺序。运行入口仍为`python tools/dev.py host`与`sdl`。`page_index_tf`另以内部512KiB/TF64MiB复现大小文件保留阈值混用，并检查内部仅64KiB时拒写、重开保留已提交表；不删除用户数据。软件回归不代表TF实际掉电、面板响应或真实提速验收。

## 退出阅读的软件回归

`recent`检查已验证快照通知、未变化/写失败/读失败/失效介质及独立读回一致；`recent_idle`在真实TXT/EPUB中检查保存失败/取消不通知、重试成功与释放归零。`device_reading_stats`用真实产品关闭路径核对快照交接后首页不重读日志、媒体代次改变拒用；`device_management`与`shelf_view`分别核对首页缓存键和完整像素的分钟内一致、周余数进位及分钟边界失效。GC16退出扫描、统计同步和保存屏障保留；软件检查不代表退出耗时或面板实测，新批固件构建刷入另按用户确认执行。

## 外部背景专项回归

主机paper用独立生成的原生4位灰度PNG核对全部像素、左右边缘、缩略分页/缓存、缺失源、错误摘要、坏缓存、分配失败，以及TXT/EPUB首次NEXT/PREV、失败回执、挂起恢复和跨进程式重新打开；style覆盖旧schema与新256B schema8往返。device_refresh检查静态灰底不累计、第四次大面积灰阶迁移、未对齐/行位图一致与失败不提交。网页资源测试独立解码全部PNG行预测，检查封面/锁屏/背景的尺寸、灰阶、透明度与失败不上传原图。

可见模拟器新增tools/run_sim.ps1 -BackgroundDir <工作区目录>，缓存写Docker用户卷的独立backgrounds目录；主机也可用PN_BACKGROUND_DIR/PN_BACKGROUND_CACHE指定私有样本和缓存。原书、字体、图片保持只读。窗口/主机计时不能当面板残影或TF性能实测；新批正式构建发布仍需确认。

## Windows 环境

旧熊猫姿态仅保留诊断专用演示：先回首页，经既有`device_test.py serve`会话执行`python tools/device_test.py cmd "loading 0"`，另可发送`loading 1`、`loading 2`、`loading 3`，中间键返回。只投递给产品owner，不在控制台线程推屏，不开书或改进度；正式镜像不提供该设备入口。真实开书已改为静态封面卡，不触发这些姿态或动画扫描；不要用旧演示代表当前开书行为。

当前仓库 `D:\dev\windssea\pico_nano`，需要真实 Python3、Docker Desktop Linux 引擎；主机 Node 用于工具/安装器测试。Windows 的 python/python3 可能是应用商店别名，先用 `py -0p` 查解释器，本机已验证入口：

```powershell
cd D:\dev\windssea\pico_nano
py -V:Astral/CPython3.12.13 tools/dev.py docs
```

下文通用 `python` 在本机可以替换为 `py -V:Astral/CPython3.12.13`，其他电脑选择自己的实际解释器。开发脚本统一UTF-8输出，不修改全局Python配置。

Docker先确认Linux服务可连接；本机可用context为desktop-linux，仅按实际情况选择当前shell，不持久改变用户配置：

```powershell
docker context ls
docker --context desktop-linux version
$env:DOCKER_CONTEXT='desktop-linux'
```

[tools/dev.py](../tools/dev.py) 固定 IDF 镜像为 `espressif/idf:v6.1@sha256:81893c71bb5e570088901f21def8684c25cd2a9020281bd01b843a7655edb18c`；SDL镜像由 [tools/docker](../tools/docker) 构建为 `pico-nano-sdl:dev`。参考仓库只读，不把依赖/波形源整理进自有代码。

离线中式黄历的固定MIT源码及派生历表见`LICENSES/calendar-manifest.json`；`node tools/generate_chinese_calendar.cjs --check`复跑生成物和逐日年度摘要，不联网。主机`chinese_calendar`用同源C查询对照1970..2100全部47,847日，包含闰月、干支、节日和完整宜忌；这不代替设备时间来源、面板显示和真实睡眠验收。

## 日常命令和产物

2026-10-21开发配置使用SDK USB/WiFi共存（`CONFIG_ESP_PHY_ENABLE_USB=y`），不再手动切换USB数据pad；OTA的TLS使用`CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC=y`将工作内存放入PSRAM，保留完整证书校验。已有`build-*/sdkconfig`不会自动继承修改后的defaults，复跑相应构建前只同步这两项及Kconfig互斥的内存分配选项，保留板级/CI时序隔离；源码编译门会拒绝旧的USB关闭或TLS内部内存配置。诊断构建不替代正式板级/CI构建；本批用户已另行授权1.0.2正式构建发布及远程OTA测试。

阅读统计检查为主机`reading_stats`、`device_reading_stats`和`bookmark_lock`：前者覆盖门控/跨日/校时/换书归档/重启/坏档保留，第二项用真实产品main和TXT/EPUB验证首屏不加载统计、成功翻页、失败扫描、重绘与存档恢复；硬件接口为替身。SDL新增`reading_stats_window`，通过真实菜单/锁屏/加载延迟旅程与跨进程文件快照核对正文停留、翻页和持久恢复。窗口使用主机时间，执行时间及端口延迟都不是TF、面板或睡眠功耗实测；正式板级/CI和实机诊断按本批授权分开进行。

tools/test_local_system_startup.py的--staged-prepare使用产品同源的源/排版两个阶段；--sources-only在源准备后立即点击，检查0次空闲布局、1次前台布局，完整书/字体身份已就绪。--interrupt-layout --baseline-warm --baseline <独立旧观察器>在实际首屏布局完成时注入新输入取消，再点击；要求旧对象丢弃/新对象保留，点击阶段旧书SHA一次/新零次、完整三帧一致。--expect-layout用于完整候选交接，--paint-unshown继续演练原8节点正文预绘。普通PC仍重查外部修改；固定文件port仅模拟设备READ排他约束。local-samples的原准备矩阵改为分阶段，另加local-idle-source-handoff全量源后点击；中断版本对照需指定独立冻结观察器，不能把同一程序切换策略称为旧固件。hot_host/immutable另在首字度量期间及布局完成后取消，检查对象/菜单缓存保留、失败不提交进度、原帧重试及TTL/USB归还；这些是软件行为，不是TF或面板计时。

`tools/test_local_identity_scratch.py --binary build-host/test_device_identity --output build-dev/local-identity-scratch`复制并完整校验用户`testBook`与`testFont`的全部文件，每份分别在64KiB与1B池预算下比较自管DMA工作区和显式关闭能力后的原借用策略，输出明确标为同程序策略对照。可用`--baseline <独立旧产品观察器>`改为独立版本对照；不将切换同一程序的策略冒称旧固件。该工具已加入`local-samples`。观察真实设备适配器的逻辑fread次数、字节及池分配，PSA/DMA接口为替身，PSA替身暂存整个输入的主机堆在池账本之外；不是TF事务、设备总内存或耗时证据。MOBI/PDF仅参加摘要，不表示支持阅读；原件SHA必须保持。`device_identity`另检查192KiB池中150KiB界面缓存不因多余摘要缓冲被回收，关闭能力的原策略作为对照，并保留内部余量、PSRAM栈与失败退路。

`tools/test_local_menu_probe.py --binary build-host/device_menu_probe`在全新一次性Docker中复制全部用户书籍，逐款把四款用户字体副本装到固定系统字库路径，驱动真实`app_main`首页/设置/传书/书库路由。每款记录冷进入和四轮往返的stdio读量、seek/stat、字体创建与字宽/光栅轮廓加载、池峰值及17张完整4bpp帧；可用`--baseline <旧输出目录>`逐字节对照。最近阅读预览由三本真实文件的元数据种入，不代表阅读位置/内容身份验收；硬件接口为替身，单调时钟记录的是主机经过时间，不能当TF/面板耗时。已加入`local-samples`；`font_cache`另检查五个不同字号的常用字符反复交替后不再加载轮廓，以及原回收/低预算/故障退路。

同一入口加`--cancel-system`在首次完整字库/菜单缓存就绪后，向真实产品`system_font_ready`注入已取消的准备范围，断言退出后仍保留源/UI/池占用和READ租约；随后的同路径重试不得打开字体、读字节或新建引擎，继续核对原17张菜单帧。`local-samples`分别运行普通及取消两组，后者输出`build-dev/local-menu-cancel`。`font_identity`另查公开打开接口在入口/源验证中取消及替换请求，`device_management`在四个检查点取消，保留原失卡、坏字体及显式交接检查。这些是软件回归，不是人为取消状态下的实机速度；旧基线必须由含同一观察探针的原产品源码独立冻结，不能用新行为改名作旧版。

`--system-failure missing|corrupt`另用每款用户字体的缺失或改坏首4B的私有副本，核对反复菜单不再读字体、末轮不创建引擎，原17帧与独立旧探针对照。第18帧是恢复正常字体后的书库，可传`--recovered-baseline <普通菜单输出>`与其`16-library.raw`直接比较；逐字体交替检查显式资源释放和媒体代次变化后的重试，再检查租约配额/写者占用、一次IO错误和OOM不阻止后续加载。恢复副本只在一次性容器端口夹具中持WRITE租约写入，不是上传事务验收；重挂同一份私有书库时明确保留菜单预览种子，不把它当真实阅读记录。`local-samples`增加独立`local-menu-missing`/`local-menu-corrupt`两组；每次须全新容器，不能在同一容器连续复用固定`/sdcard`和`/data`目录。

`epub_cover_page`检查独页封面竖图/横图/极长图/方图的原图比例、双向居中与实际像素边界，另检正文夹图/配文/多图/徽标及坏图占位。`tools/test_local_cover_fit.py --capture build-host/epub_app_capture`用用户全部EPUB和实际霞鹜文楷逐本捕获前三页；可传`--baseline <修改前捕获器>`逐完整帧、页脚和源位置对照。该入口已加入`local-samples`，原件只读，窗口与主机结果不代替面板验收。

0.6.15的封面重绑检查为`cover_resident`，以1/2/13个公开边界样本对照原缓存路径、随机子集/环形换序、继续阅读重复、来源变化、取消及USB；不替代实际书籍。`tools/test_local_cover_resident.py --binary build-host/cover_resident_validate`扫描全部用户EPUB/TXT副本，每13本一组，比较41次完整帧并统计真实PNCV文件读取。`tools/test_local_cover_priority.py --binary build-host/cover_priority_validate --rebind-before-write`在尚未落盘时换序、返回首页再回书库，对照最终PNCV完整字节与唯一写入次数。两者已纳入`local-samples`，原件SHA须保持；端口读取计数和主机画面不是实卡或面板计时。

0.6.14的`device_async`覆盖真实输入线程对UP占槽的两次空触点和终点投递；`tools/test_local_device_shelf.py --binary build-host/device_shelf_validate`用用户整库副本驱动真实产品翻页路由，覆盖三列/四列/列表、只有DOWN/UP的快速滑动、略斜横滑、普通空报告、垂直/多点取消及首末页。固定`/sdcard`路径仅在全新一次性Docker中创建，脚本不接设备或映射TF；已纳入默认Docker `local-samples`，原生运行须改用该容器入口。SDK替身与窗口不能代替实际触控验收。

0.6.13追加七项`device_sleep_*`检查及`tools/test_local_lock.py --binary build-host/device_lock_validate`（已接入`local-samples`），用用户全部EPUB/TXT与四款字体的副本驱动真实产品锁屏/唤醒路由，每组检查三次锁解锁、完整像素/位置、旧电源事件清理、恢复扫描失败后原位重试及关闭池归零。睡眠适配器的GPIO/PMU/SDK接口为替身；可见模拟器只用于观察锁页/正文，不模拟实际低功耗或硬件唤醒，不能把两者代替真机验收。

0.6.12追加`text_inspect`、`shelf_gesture`及`shelf_gesture_window`专项；`tools/test_local_text_inspect.py --binary build-host/test_text_inspect`只读核查用户三本TXT的一遍读取、独立逐字符检查点与Python完整SHA，`tools/test_local_shelf.py --sim build-sim-sdl-idf/pn_sim`核查用户全书库三/四列、左右滑动、封面冷暖完整字节与菜单往返；两者已纳入`local-samples`。这些文件读取/CPU计数不代替真实TF、触控和面板计时。

`text`增加缓存内/跨块的UTF8最短形式、代理区和Unicode上下界，使用1～17字节及256字节短读检查字符/范围与损坏时输出保持。`text_inspect`另记录仅摘要和已知身份后仅探测的CPU时间，仍用独立逐字符检查点对照；比较构建须注明优化/消毒器，不能把主机时间当设备时间。`tools/test_local_text_decode.py --sim build-sim-sdl-idf/pn_sim [--baseline <旧窗口程序>]`在三本用户TXT×四字体副本上比较打开、两次向后和一次向前的48张正文帧/源位置、反向页像素及关闭池归零；已加入`local-samples`。窗口退出会先保存回书库，脚本明确排除最后的书库帧。

语义持久缓存的同源检查为`semantic_snapshot`（事件/结构校验）、`semantic_file`（真实文件/配额/租约）、`semantic_disk`（真实关闭重开、短章/长段、整书SHA、完整帧/位置、损坏/空间不足/2MiB及同路径换内容），窗口旅程为`semantic_cache_window`（两进程、SHA保留、命中不再正文建模、损坏重建和工具菜单抑制）。缓存目录是内部状态root下`semantic`，不在TF上传目录；这些是软件检查，不是面板首显/稳定计时。

`semantic_steps`观察真实文件端口每次最多一次4KiB写入，并把flush/fsync/close/rename分成不同调用；覆盖暂停续写、部分写后放弃、写入/同步/替换失败和低空间/介质失效时旧包保持。`semantic_disk`另检查实际阅读器的新输入、重绘、热挂起及关闭优先释放暂存，安静后可重试；BUSY不能当作已存。底层系统调用的真实耗时不由这些软件检查证明。

`semantic_snapshot`新增真实章节分槽跨会话加载、读/CRC/解码各边界取消、32个加载/解码分配点单次故障、旧单槽兼容和坏尾退路；逐有效字段核对语义，不把C结构padding当作事件内容。`semantic_file`同时覆盖同书多章共享原配额及每步4KiB读取，`source_cache`逐字节核对512/1024/2048/4096供数窗、跨界、大读取、回收和错误。

`semantic_snapshot`另固定分步前版本1载荷摘要，逐准备阶段检查取消后重试、旧包未被提前交付、pin/回收及前台热复放、存储忙/端口身份变化、低内存、跨4096字节字符串和介质变化；完整事件复放与原源对照。`resource`检查基路径/片段/合并路径取消仍是`PN_CANCELLED`且输出不变，坏UTF-8仍拒绝。细阶段计时为`epub.snapshot.count/alloc/zero/header/records/crc/header-crc/offer`，设备需诊断配置，主机需Timing；这些不代替真实面板和最长系统调用测量。

`xhtml_pass`将可重置冷解析与原双遍通用sink逐事件、样式、位置和全章统计对照，观察XML次数和章节供数字节；覆盖超过128KiB的流式章、后置样式隐藏无效资源、多个前置head、小页完成仍拒绝坏尾部/CRC、隐藏/重复锚点及输出保持、稀疏检查点旧值、内存回退、取消和失卡。XML供数是软件计数，不是TF物理事务；仍须可见窗口与真实面板验收。

`xhtml_compat`用内存片段检查词法边界、分块、声明/CDATA/实体、截断根、输入错误/取消、逐分配失败及嵌套XML诊断。综合入口追加`tools/test_local_compat.py`，只从用户原书提取实际失败章，独立构造修正副本并对照1/17/4096字节短读、整本事件摘要、实际字体全帧/后续分页位置、受限池、v1/v2缓存重开及坏CRC/缺失结束根不出半帧；结果在`build-dev/local-compat/`。正常版本1包继续可用，成功容错的章单独写版本2，不能把其接管暂存当落盘。首次异常源多一遍检查，主机结果不代表设备响应或全格式兼容。

`cover_steps`用真实文件观察封面缓存每次最多4KiB写入，逐正常阶段中断后验证原像素重试不再解码；另覆盖取消暂停、低余量、来源变化、部分写后失卡、写入/同步/替换失败、模拟FAT不可覆盖的备份读取/回滚和零租约。`cover_window`检查真实窗口循环的冷提取/重开缓存像素一致、细步骤、键盘输入期间取消/重试及退出。CRC分块与系统调用计数不是时间保证；真实FAT掉电、最大同步/关闭耗时和面板响应另验。

POSIX的`cover_window`持久化场景等待三条实际`cover.cache-clean`回执，再由SDL信号处理转成正常QUIT；测试显式启用其信号处理，要求退出成功与池归零。30秒仅为卡死看门狗，不把1500ms脚本等待当作全部fsync完成上限；原同步/清理次数、三包落盘、缓存重开整帧及中断暂存检查保持。非POSIX沿原脚本退出，不以主机文件系统时序推导设备指标。

| 命令 | 产物/行为 | 证明什么 |
| --- | --- | --- |
| `python tools/dev.py docs` | 检查项目Markdown链接/代码块、分区与vendor/字体摘要 | 文档引用/复用来源有效 |
| `python tools/dev.py host` | build-host；同源C、ASan/UBSan、真实文件/HTTP、SDK-stub及Python/Node工具测试 | 主机软件行为，非真实无线/面板 |
| `python tools/dev.py sim` | build-sim-idf、build-sim/artifacts | headless PGM与调度场景 |
| `python tools/dev.py sdl` | build-sim-sdl-idf；窗口程序及dummy交互回归 | SDL自动旅程，不自动打开可见窗口 |
| `python tools/dev.py sdl-run` | build-sim-sdl-run，Release；启动可见窗口 | 人工观察同源界面，非设备性能 |
| `python tools/dev.py firmware-ci` | build-ci-s3，独立sdkconfig.ci | CI/保守时序交叉编译与size |
| `python tools/dev.py firmware-board` | build-board，独立sdkconfig.defaults | 已核对Zbit120MHz板级编译与size |
| `python tools/dev.py firmware-diag` | build-diag，sdkconfig.defaults叠加sdkconfig.diag，版本带`-diag` | 串口测试控制台诊断镜像；禁止打包发布 |
| `python tools/dev.py factory-data` | build-dev/factory-data.bin、factory-wallpaper.bin | 生成首装空镜像；不写设备，不用于默认升级 |
| `python tools/dev.py installer` | 计划测试+build-dev/installer-site | 生成本地站点；不发布、不连接设备 |
| `python tools/dev.py local-samples` | build-dev/local-samples/report.json | 本机私人书/字体独立验证，不作为公共CI依赖 |

命令日志在 `build-dev/logs/`。相同构建目录串行，不并发启动两个Ninja；执行未结束时读现有会话/日志，不因观察超时反复重启任务。`--native`可使用本地安装工具，仍要记录实际工具链及依赖版本。

设备路由测试使用固定`/sdcard`、`/data`作为硬件替身的存储根。Docker默认在一次性容器里提供；GitHub临时Linux runner在CTest前以`sudo install -d -o "$(id -u)" -g "$(id -g)" /sdcard /data`建立当前runner可写目录，测试本身以普通用户运行，不跳过断言。原生运行须使用专用、无实际设备挂载的隔离环境，不能把产品TF或已有数据目录交给这些夹具。

SDKCONFIG按环境隔离：CI与板级都有各自build目录/sdkconfig，不能拷贝CI配置覆盖板级或把本机生成sdkconfig提交成基线。120MHz只适用于核对器件。当前无线适配要求 `CONFIG_ESP_PHY_ENABLE_USB=y`；检查defaults及实际build配置，不据缓存旧构建宣布新源码已编译。

## 开发时保持可见模拟器

充电图标演示可加`-Charging`，例如`tools/run_sim.ps1 -Demo -Charging -Script home`；不加时为非充电演示。它将`PN_SIM_CHARGING=1`交给同源界面，电量仍是PC演示值，不能作为PMU/功耗实测。

其他电脑首次拉取源码，不需要私人测试书/完整字库也可运行原创演示库：先`python tools/dev.py sdl-run`构建，再`powershell -NoProfile -ExecutionPolicy Bypass -File tools/run_sim.ps1 -Demo`。依赖Docker Desktop Linux与WSLg；Windows可按上文用`py -V:Astral/CPython3.12.13`代替python。演示输入在忽略的build-dev/demo-library，状态独立保存到Docker卷的/data/demo-samples；不扫描私人目录。已有窗口会保留，重建后先`docker stop pico-sim`再启动。默认不加-Demo仍使用本机tests/testBook与tests/testFont，只操作独立副本。

缓存基础专项为`cache_file`、`page_index`、`wallpaper_cache`、`paper`、`reader_app`和`epub_app`。覆盖缺目录/坏主包有效备份、每个提交步骤中断、失卡后不清理重挂载路径、原生像素，以及索引满盘时真实进度成功保存、正常挂起/恢复；取消不是缓存MISS。主机为真实临时文件/SDK替身，不代表FAT掉电或面板验收。

TF增量索引随上述可见启动器默认启用，用户/演示缓存分别保存在Docker卷`/data/user-samples/reading`与`/data/demo-samples/reading`。可传`-NoReadingCache`切回内部窗口作策略对照，旧缓存/用户位置保留；手动运行程序时用`PN_READING_CACHE=<可重建目录>`启用，空值使用内部退路。不要将模拟器目录映射为实际设备TF卷或原件目录。

主机`page_index_tf`检查1800个边界跨512项RAM窗口、版本/布局隔离、整表SHA、重算CRC伪造、摘要读后取消续建、可信根先提交而TF未发布时中断、孤立大暂存恢复、命名空间GC/根配额与失卡归还。`reader`另检查解码检查点不能充当上一页页首。SDL`tf_index_window`用原创TXT、文字EPUB和图片EPUB，比较冷/暖、PREV/NEXT、坏/缺/不可写缓存共48对完整原生帧；这是同程序后端策略对照，非旧版或真机耗时。GitHub源码CI新增独立SDL任务，完整窗口回归可在其他电脑复跑。

`tools/test_local_tf_index.py --capture build-host/epub_app_capture --baseline <独立旧版capture> --output build-dev/local-tf-index`逐本检查私人EPUB前三页；可用`--books`和`--font`指定本地样本，原件只读。候选通过`PN_EPUB_INDEX_IDLE`显式推进真实延期写入，再跨进程重开，比较旧版/候选冷页/候选暖页的完整像素、位置、原池上限与关闭归零。报告中的host_total_ns包含开书/翻页/落盘/关闭及工具开销，不能称物理开书耗时；没有baseline时仅作同程序冷/暖对照，--limit明确为子集。

```powershell
python tools/dev.py sdl-run
powershell -NoProfile -ExecutionPolicy Bypass -File tools/run_sim.ps1
```

第一条构建并启动；第二条可直接调用窗口启动脚本。源码重建后，先确认并停止旧 `pico-sim` 再重新启动加载新二进制；脚本会保留已运行窗口，不自动将它替换成新源码。关闭窗口也会结束对应容器。依赖WSLg；`docker logs pico-sim`查看输出，每次真实呈现PGM在 `build-dev/sim-frames/`，状态默认保存在 `pico-sim-data` Docker卷。

默认窗口显示阅读首页，B书库、H首页、C继续；书库方向键聚焦、Enter打开，PageUp/Down翻库页。管理页数字1/2/3是左返回/中首页/右确认；阅读S排版、P预览、Enter应用/Esc取消，L锁页预览与返回。脚本输入可用 `-Script 'settings,back,fonts,back,wallpaper'`；无quit时回放后仍保持可操作。

局部按下反馈开发演练可传`tools/run_sim.ps1 -Feedback`（`PN_SIM_FEEDBACK=1`）。脚本`press:X:Y,wait:MS,move:X:Y,release:X:Y,focus-lost`覆盖保持/滑出/失焦，反馈PGM以`feedback-`前缀保存，不改变普通帧序号；`PN_SIM_CLOCK`只为自动对照固定状态带。设备资格开关`CONFIG_PN_UI_FEEDBACK`默认关闭；可见PC反馈不证明FOLLOW DU光学效果或真实扫描时间，资格镜像仍按本批构建授权与面板验证流程处理。

反馈定稿演练可用`press:100:600,move:100:850,release:100:850,wait:750`，日志`settle=1`及`feedback-*-settle.pgm`是空闲维护回执；`PN_SIM_SETTLE_FAIL_ONCE=1`仅用于软件失败/重试对照。320ms安静等待与1秒重试不代表面板耗时，设备仍须验证新输入到达定稿前/中的延迟与灰区恢复。

字体连续列表软件演练传`tools/run_sim.ps1 -Follow -FontDir <工作区内至少7款字体的目录>`（`PN_SIM_FOLLOW=1`），例如`-Script 'library,fonts,press:400:820,move:400:520,wait:180,move:400:350,release:400:350,wait:1500'`。管理首页键脚本为`key-home`，`home`仅代表字母H，不能用来验证管理三键路由。`PN_SIM_FOLLOW_TRACE=1`记录阶段/offset/回执/代次；`PN_SIM_FOLLOW_CAPTURE=1`配合FRAME_DIR保存实际窗口像素，`PN_SIM_FOLLOW_FAIL_ONCE=1`仅模拟首次逐相失败。有效字体、跨页惯性、框外保持、故障恢复、失焦/导航和低预算由`font_scroll_window`检查；不能据窗口速度宣称墨水屏流畅，实际SDK构建及光学资格仍待完成。

设备列表已绑定独立`CONFIG_PN_UI_FOLLOW`资格入口，默认关闭，可与`CONFIG_PN_UI_FEEDBACK`独立组合；两套sdkconfig基线未启用。`device_list`及`device_list_no_feedback`编译真实main资格路径和原波形，以SDK替身覆盖VCOM门、归一、原相位、后缓冲、灰阶定稿、失败/欠载和实际UI退出；`device_list_boot_*`另检启动失败不注册/不推屏。`device_toc`和`device_toc_no_feedback`另用原创54项EPUB验证真实目录绑定、半程退出、排空确认及失败GC恢复；`toc_motion`检查跨页/部分行命中、分组/失败跳转、尾部当前项和2MiB退路。它们不是实际IDF交叉编译或光学验收。新批构建发布按当批用户授权执行，资格镜像和默认发布镜像明确区分。

目录连续滚动在书库打开EPUB后用同一`-Follow`入口，脚本例如`library,enter,toc,press:400:900,move:400:500,wait:180,move:400:250,release:400:250,wait:1800`。`toc_scroll_window`使用原创48章/54项目录，检查真实事件、跨页、框外保持、灰阶定稿、原位置重开、按下反馈、失焦/失败恢复和低预算。独立`--book`窗口目前保留旧分页；主产品与`--library`才绑定该资格路径。

书架焦点演练使用`library,wait:800,toc-down,toc-down,toc-up`，其中`toc-down/up`只是SDL方向键脚本别名，不要求已打开目录。`shelf_focus`逐字节对照三/四列、四种风格、列表/首页、真实灰阶缩略图及缺图卡；`shelf_focus_window`验证真实键盘事件、焦点往返像素、外置补字、选书阅读及返回。`device_management`另检实际设备底图/三键、取消/失败/代次和状态带恢复；SDK仍为替身。这些测试不证明面板光学流畅度。

本机综合测试与可见模拟器默认扫描用户提供的 `tests/testBook/` 和 `tests/testFont/`，新增文件在下次运行时自动纳入；不生成或混入示例书。`tools/run_sim.ps1`先用`tools/prepare_local_samples.py`复制到被忽略的`build-dev/user-samples/<随机ID>/`，记录原件SHA，阅读器删除/覆盖只作用于副本。原件目录已被Git忽略，私人书籍和完整字库不得加入公共fixture、固件或发布包。修改源码后重建并重启窗口，新增资源也须重启以加载新副本。

可见启动器将这批新副本另挂到固定`/samples`：程序使用`/samples/books`、`/samples/fonts`，宿主副本仍每次独立。用户样本状态/缓存位于`/data/user-samples/{state,covers,wallpaper}`，与旧生成样本分开，旧记录保留。这样重启不会只因随机副本目录变化而丢封面缓存/字体路径；未更改书籍和mtime时复用已有缓存，新增/变化文件仍须正常校验或重新提取。首次从旧`/work/build-dev/...`路径切换需要生成一次新键。

开发时可传`tools/run_sim.ps1 -CoverCacheNamespace qa-20261015`使用独立`/data/user-samples/covers-qa-20261015`目录，观察封面冷提取；同命名空间后续运行可检查重开缓存。名称只接受小写字母/数字和连字符，最长48字符；不删除默认缓存或改变阅读状态目录。仍须先停止旧窗口再启动；主机文件系统和窗口耗时不能代替实卡/面板测量。

`python tools/dev.py local-samples`按实际EPUB/TXT依次跑解压/出版物与封面缓存、字体设置、mimetype兼容/损坏拒绝、内存、跨进程阅读缓存、不支持格式和逐章正文解析；某个样本矩阵失败仍完成其余矩阵，最终非零退出，不能把开书成功当全书兼容。报告分别在`build-dev/local-samples/`、`local-font-settings/`、`local-mimetype/`、`local-memory/`、`local-cache/`、`local-unsupported/`、`local-chapters/`。

该入口也运行`tools/test_local_publication.py`，用同目录真实EPUB比较同步/分步的全部元数据与spine关联，逐步取消/恢复/关闭、介质换代，并在元信息最小的一本逐个注入分配失败；副本另检container/OPF坏CRC、截断和内部DTD拒绝。结果在`build-dev/local-publication/`；`xml`单元检查交错池、4KiB推进、源尾错误和分配清理，不替代真实输入到面板回执计时。

`tools/test_local_zip_job.py --binary build-host/zip_job_validate`也已接入综合入口，使用真实EPUB独立副本比较原同步打开与可恢复打开的全部目录/资源字节，检查每步读取配额、1/17字节短读、预取消及读取后取消继续、失效源/IO、目录快照不准入；最小样本覆盖每步放弃和逐分配失败，退出池须归零。报告在`build-dev/local-zip-job/`，FD源接口读量不是TF物理事务或整机内存。`zip_job_oracle`复跑原Python zipfile解包oracle；`zip_job`另用原始ZIP边界片段覆盖空归档/最大尾注、超过128KiB目录及大量扩展字段、ZIP64拒绝、同哈希不同名及重复名，不能作为真实书籍体验替代。

`tools/test_local_cover_priority.py`用真实EPUB/TXT每六本分组，比对同步与产品分步路径的完整缩略图/元数据/PNCV字节，检查所有可见结论完成前没有缓存write/fsync、继续阅读重复槽不重复解析、写入暂存放弃后不重解码。报告`build-dev/local-cover-priority/`；此处“可见完成”是可绘制状态，实际显示回执仍由设备/SDL控制层确认。

该工具可传`--baseline <旧cover_priority_validate>`比较同源副本的新旧缓存完整字节，记录文件端口调用与源缓存峰值；`--deny-source-cache`压低父池可选分配余量，并用独立可回收前台对象检查零驱逐、直接读取退路及像素/元数据一致。可选`--compression-probe`保留历史zlib/RLE尺寸探针，默认不执行，也不改变产品格式。端口计数/主机编码大小不能证明实卡提速。`crc32`单元以独立逐位oracle/标准向量核查任意初值与分块，`semantic_snapshot`另在每个载荷CRC块后注入取消，检查无事件/统计发布、无源XML回退及随后精确命中。

`tools/test_local_semantic_probe.py`从真实EPUB生成实际语义缓存，核查跨章新文件缺失为0载荷读取、旧单槽不匹配仅152B包头读取，且不申请完整包、命中完整包字节不变、正文事件一致、坏头/坏载荷回退、低内存/取消/失效介质清理；额外覆盖用户刀剑样本的容错章。可选`--baseline <旧epub_app_capture>`比较同书/字体/状态的首帧、跨章帧和缓存包。报告`build-dev/local-semantic-probe/`，文件端口计数不等于TF总线实际读量或响应时间。

字体设置逐本核查管理全局默认、四款实际字体的单书覆盖、全局变化保留覆盖、恢复继承、取消预览及显式系统字体；副本数字前缀固定行次序，避免把Python码点顺序误当产品拼音顺序。字体探针以整组正文码点并集检查五种字号和灰阶/二值绘制，单字体缺字数量与引擎状态分开，探针通过不等于全字覆盖；当前用户样本未含完整鸿蒙系统字库，不能据此关闭其删除保护/全字补字的实际资源验收。

内存矩阵在1/2/4/6MiB池检查普通字体，在6MiB追加全部用户字体，逐阶段保留pool begin/end/peak/attempts、九类内存及六类缓存账本；每类peak不能相加当同时峰值。除prepare结果也记录实际开书/翻页/返回状态，拒绝损坏/IO误报，单场景超时保留日志并继续其余矩阵。关闭used/live必须归零；低预算明确OOM属于退路结果，不能计为成功阅读，报告另列reading_opened、controlled_oom以及默认6MiB是否全部打开。主机的SDK heap/stack不可用；设备诊断`CONFIG_PN_PROFILE`另记录内部/PSRAM空闲、最低水位、最大连续块及任务栈，仍须采集真机日志。

跨进程缓存核对整帧、完整书源SHA、语义包和分页索引、坏包重建；百分比跳转后先翻页往返清除会话临时返回入口，避免把页脚状态差异误判为正文缓存差异。TXT不使用EPUB语义包，单独记录`.pni`，不能将`model-load`缺席当TXT无缓存。显式指定其他私人清单时可传给`tools/test_local_samples.py --manifest`，例如：

```json
{"files":[{"kind":"book","path":"tests/本机样本.epub"},{"kind":"font","path":"tests/本机字体.TTF"}]}
```

原件只读，仅复制到隔离目录。`tools/run_sim.ps1`可指定 `-Books/-Font/-FontDir/-WallpaperDir` 和 `-Timing`，容器输入须在工作区内；未指定壁纸目录时用空目录。模拟器时区Asia/Shanghai，电量为演示值，锁页预览不模拟PMU功耗。预算上限6MiB，低预算可降，不可扩大掩盖设备故障。已有公共小型边界fixture仅用于单元回归，不能替代用户资源的综合测试和可见验收。

`root_navigation_queue_window`使用既有公开边界文本，分别对四根页和反馈开/关注入扫描中第二次底栏接触，核对最终整帧与串行点击一致，并验证旧内容区触点仍拒绝。`PN_ROOT_RACE_ARTIFACTS`可保留全部日志与画面；未设置时，首次最终帧差异会先复制产物到模拟器构建目录内的独立`artifacts/root-queue-failure-*`目录并打印路径，容器退出后仍保留。第二点击及密集导航像素测试均固定容量显示输入，完整帧/次数/pending断言保留；`race-root:延迟毫秒:起点X:起点Y:终点X:终点Y`在延迟后释放起点并向终点投递独立点击，仅最终松手确认脚本。`PN_SIM_CAPTURE_CANCELLED=1`仅供竞争诊断捕获已成功显示、随后因新输入取消准备的帧；默认仍跳过这类开发截图，不改变成功显示回执。模拟等待与公开边界样本不代替真实用户整库/字体及面板验收。

`root_navigation_coalesce_window`另查四根页、反馈开/关的密集独立点击：`race-roots:延迟毫秒:首目标:后续目标1:后续目标2:末目标`使用0～3底栏编号，首目标扫描中投递另三次完整接触，核对最终完整帧与串行末目标相同，积压三目标只准备最后一个。`race-focus:延迟毫秒:起点X:起点Y:移动X:移动Y`注入失焦后保持左键的移动，最后才松手，不能把同一持有变成新点击。`PN_ROOT_COALESCE_ARTIFACTS`保留原始日志/帧；扫描中注入须在日志确认pending，不能只凭脚本字符串断言竞态发生。空闲检查须独立配置`--cover-cache`启用索引，冷缓存、释放后等待才要求建索引，不能对未初始化模块要求成功日志。共享`async`及实际`device_management`另查批次上限、后续取消、优先电源项、同一持有、多点/滑入和最终空样本的释放。

`tools/test_local_root_navigation.py --sim build-sim-sdl-idf/pn_sim`已接`local-samples`，重新复制全部用户书籍/四款字体，逐字体比较密集点击和失焦持有的最终整帧、关闭池归零及释放后空闲索引。可选`--baseline`只接受含同样竞争脚本入口的独立冻结程序；原件SHA保持，记录旧/新导航尝试次数，不能把次数直接换算为面板扫描减少或真实速度。开发工具中的700ms等待只制造积压窗口，不是产品延迟或面板实测。

### 章节版式对照

章首的栏位和线段以 1024 单位栏宽记录。全局图选、单书图选、TXT 和 EPUB 共用同一套几何与动态章号。用安装 Pillow 的 Python 运行 `python tools/build_chapter_ornaments.py` 可从[山水线描原稿](../assets/chapter-press/ornaments.png)、[角楼檐角原稿](../assets/chapter-press/corner-eave.png)和[艺术章首确认稿](../assets/chapter-press/art-openers.png)重建图选和书页使用的两档透明墨量。常规构建直接编译制备好的花饰。模拟器回归入口为 `simulator/test_style_window.py`。另见[字排探索稿](../assets/chapter-press/type-cuts.png)与[设计提示词](../assets/chapter-press/prompt.txt)。

## 真机串口自动测试（诊断镜像）

自动回归需要放置原创样书或阅读背景时，优先使用设备的局域网或热点传书。用毕删除夹具并恢复原网络与首页。仅在验证 USB 传书本身时进入 MSC 模式，设备进入该模式会断开 COM3。

`python tools/dev.py firmware-diag`构建`build-diag`，在板级默认上开启`CONFIG_PN_TEST_CONSOLE`与`CONFIG_PN_PROFILE`，应用版本为`<版本>-diag`，设置页可见；产品/发布构建关闭性能计时且不编译该控制台，钩子为空。指令语法与合成时间线在`components/pn_ui/pn_test_console.c`，设备与模拟器共用；设备在输入任务的触摸采样层用合成采样替代一次读数，因此三键、阅读手势和底栏导航仍走产品原代码，但不覆盖触控芯片I2C/固件本身。截屏在显示任务两job之间读取epdiy已显示参考（后缓冲），回传board布局4bpp并逐行CRC，`known=0`表示参考未知。每个显示job完成后上报`PNT 0 display kind start end ms status`，时间为设备esp_timer毫秒。

常规诊断构建启用任务栈末端观察点。仅排查堆越界时可在独立构建目录把 `sdkconfig.heap-check` 追加到 `SDKCONFIG_DEFAULTS` 末尾。轻量堆哨兵也会增加每次分配的开销，带蓝牙的诊断版曾在局域网服务就绪后无法为 SDMMC 分配 512 字节。传书回归需核验文件读写和 DMA 余量，不能仅凭服务启动判定通过。

| 指令（每行`<seq> <verb> ...`） | 作用 |
| --- | --- |
| `ping` / `version` / `status` | 连通、版本与ELF摘要、view/输入原子计数（不遍历堆） |
| `heap` | 两次显示任务之间读取内部、DMA、PSRAM 空闲量和最低水位以及任务栈余量。为避免触发 TLSF 全堆遍历，串口命令不再返回最大连续块 |
| `cache 3` | 仅下一次归档开书跳过热会话和持久阅读状态，供无书籍缓存诊断。等待日志显示 Isolated archive open armed 再开书。退出该书不保留热会话，已有进度文件保留 |
| `tap X Y [ms]`、`long X Y [ms]`、`swipe X0 Y0 X1 Y1 [ms]` | 合成触点；Y可到1399以覆盖屏下键区 |
| `key left\|middle\|right [long]` | 屏下三键（中心80/240/400，Y=1340） |
| `power` | 合成电源短按；锁屏后唤醒仍须实体键 |
| `shot` | 回传当前已显示画面 |

刷写只写应用分区：`build-dev/device-venv/Scripts/python.exe -m esptool --chip esp32s3 -p COM3 write-flash 0x20000 build-diag/pico_nano.bin`（venv由`py -m venv build-dev/device-venv`并安装esptool创建）。打开串口会触发一次USB复位，所以`tools/device_test.py serve --port COM3`常驻持有端口并记录`build-dev/device-test/<时间>/serial.log`与`results.jsonl`；其他终端用`tools/device_test.py cmd "tap 85 1150" --brief`、`shot out.png`、`tail`。手势返回首个/最后显示job相对合成首采样的时间及期间产品计时日志。`sdkconfig.diag`另开`CONFIG_PN_DIAG_NO_AUTO_LOCK`（不自动锁屏，电源键锁屏保留）与`CONFIG_PN_DIAG_NO_LOCK_SLEEP`（锁屏只轮询不浅睡，`power`指令也可唤醒，硬件睡眠/唤醒须在非诊断镜像另测）。控制台启动后常持禁浅睡锁（产品默认空闲自动浅睡会让USB串口停止响应），并把产品日志改为整行非阻塞写入驱动、电脑不读时直接丢弃（驱动VFS逐字符50ms超时会拖住产品任务），所以诊断镜像不能用于功耗测量。进入传书无线或USB传书会断开串口；串口日志本身改变时序，结果是诊断镜像上的近似值，不等于产品镜像、光学稳定或功耗验收。模拟器脚本可用`pnt:<指令>`复用同一语法。

## EPUB 与性能诊断

`tools/test_local_foreground_open.py --binary build-host/device_menu_probe --scenarios --output build-dev/local-foreground-open`已纳入`local-samples`，在全新一次性Docker中复制全部用户书籍/字体，逐款系统字体驱动真实`start_reader`与`tick_opening`的普通EPUB冷开。要求加载后尚无可阅读app、逐轮完成且唯一正文回执，记录完整OPEN/NEXT/PREVIOUS三帧及池；八种场景检查目录阶段返回、摘要后返回、协作取消、锁屏准备、失卡、USB租约归还、首帧显示失败和错误内容身份，失败不得写最近阅读。默认只验证当前行为并保留画面，不能称新旧像素一致；传`--baseline <独立旧产品观察器>`才逐字节比较完整原始帧。测试端口显式报告已挂载的TF，只访问副本，不模拟实际卡吞吐/面板/低功耗；普通文件port保留外部改写检查。`--limit`只作明确子集，实际整库和低预算/设备峰值应分别报告。

`tools/test_local_zip_job.py --binary build-host/zip_job_validate --scan-prepare --output build-dev/local-zip-scan-job`在用户全部EPUB副本上，先以4096B/8读配额准备中央目录，再顺序喂入原书并完整finish；与原同步归档逐目录、逐资源字节对照，覆盖目录1/17字节短读、取消/重试、可选快照拒绝、失效源/IO及最小样本每步放弃/分配失败。配额只指目录job，后续顺序供数/收尾单独执行，不能当整个开书耗时保证。默认完整ZIP job模式保持，两模式均加入`local-samples`；`zip_scan_job_oracle`和`zip_job`另核对独立zipfile解包、坏头/重叠/同哈希/重复名状态。`test_local_open_steps.py --baseline-partial --baseline <独立旧探针>`可比较两版均先完成64KiB摘要再点击，明确区别于旧冷开基线。

`tools/test_local_open_steps.py --binary build-host/font_system_startup_probe --output build-dev/local-open-steps`检查用户全部EPUB×四款字体×正文/补字：真实首页任务先完成64KiB摘要，注入一次取消，再点击接续原任务，核对剩余摘要字节、完整身份、OPEN/NEXT/PREVIOUS三张原始帧及关闭池归零。可传`--baseline <独立冻结旧探针>`作跨版本冷开对照；默认明确标为同程序冷开/部分准备策略对照。全部原件SHA保持；书SHA启动次数为零不等于点击没有剩余摘要工作，报告单列`click.work_bytes`。`tools/test_local_identity_jobs.py --binary build-host/test_device_identity --output build-dev/local-identity-jobs`另对全部用户书籍和字体比较原同步与分步设备适配器的摘要、逻辑fread数及每步DMA归还；可传独立`--baseline`，PSA/DMA是替身且PSA主机堆不计入池，不能用池峰称设备总RAM。这两个命令已加入`local-samples`。真实`device_menu_probe --prepare-books`区分唯一正文回执和部分EPUB接管前的一次加载反馈，旧报告`one_present`仍兼容。

本机综合入口也运行`tools/test_local_middle_key.py --sim build-sim-sdl-idf/pn_sim`与`tools/test_local_font_samples.py --binary build-host/font_samples_validate`，使用用户原书/字库的独立副本，检查阅读中间键、排版保存和关闭池归零，以及字体列表首帧不打开外置小样、每轮最多一个与合并呈现。字体工具可加`--baseline <旧探针>`比较完整最终像素；未给旧工具时只报告本版行为及重绘一致，不当作跨版本像素对照。结果位于`build-dev/local-middle-key/`和`local-font-samples/`。公共`catalog_mount`只将挂载根`mkdir`替换为IDF6.1 FatFS的`EINVAL`，其余千本索引、真实文件、重开/取消/分配失败与原测试相同，不能代替实卡掉电或响应计时。

`font_startup`编译真实TXT/EPUB入口，检查外置补字引用沿同一个完整校验句柄进入排版键，该补字文件仅一次完整摘要；另覆盖缺失、同大小替换、主字体损坏、取消、失卡和显示失败的释放。`tools/test_local_fallback_startup.py --binary build-host/font_startup_probe`已接入`local-samples`，使用全部用户EPUB/TXT和TTF的独立副本，记录真实文件端口字节、完整摘要次数、画面摘要与池峰；可选`--baseline`对照修改前冻结探针。它不测物理TF或面板时间。阅读线的整帧SDL对照固定`PN_SIM_CLOCK=12:34`，保留全部像素判据，避免跨分钟HUD变化误报取消失败。

`font_startup_probe`另记录冷开至首屏的原书stdio打开/读取/字节/定位。`tools/test_local_fallback_startup.py --binary <新探针> --baseline <旧探针> --compare-io`比较两个均只做一次完整摘要的冻结探针，检查字体读取保持、原书读取/定位不增及全部原始帧逐字节一致；不带该选项时保留原双扫描补字优化的基线判据。原件仍只读、使用独立书/字体和状态副本，软件文件计数不代替TF/面板计时。

`identity_reuse_host/immutable`核查同路径、媒体、代次、READ资格、取消、旧句柄关闭及PC同大小外部改写；`font_identity_immutable`另确认已加载系统源不能覆盖所选引用的不匹配摘要/长度。`tools/test_local_system_startup.py --binary build-host/font_system_startup_probe --expect-reuse --output build-dev/local-system-startup`逐本逐字体检查系统源已加载后，选择该同路径为正文或补字的打开/NEXT/PREVIOUS。`font_system_startup_probe`仅将文件port切至`PN_TEST_IMMUTABLE_FILE`来复现设备源不可被外部写入的约束，其余阅读代码与主机同源；这不是SDK/TF/面板实测。传`--baseline <独立冻结旧探针>`逐完整帧、原书读取及后续翻页IO对照，要求恰好少读完整字体一次、峰值不增。普通`font_startup_probe`不加`--expect-reuse`另跑同一矩阵，要求保留完整字体核验；两组已接入`local-samples`。`--limit`只供开发子集，报告明确标记，不能当整库通过。

同一工具加`--warm-prepare --expect-reuse`检查未显示准备：记录空闲完整SHA/读取与0次状态写，点击阶段书/字体SHA及打开均0，再核对原始OPEN/NEXT/PREVIOUS全帧。没有`--baseline`时明确以同一个当前程序的普通冷开作策略对照；可另传独立冻结旧冷探针，不能把同程序冷/暖结果称作跨版本实测。`hot_host/immutable`增加未显示所有权、错误身份/路径/格式/策略、首次显示失败无记录、准备/接管取消、24个早期分配故障、菜单cache owner保护、低预算、已有root、TTL不反复重建、USB和媒体失效，显式启动字体的完整身份也在空闲补齐。测试已有公开边界样本只用于契约，用户整库矩阵仍使用原件副本。

继续加`--baseline-warm --expect-layout --baseline <独立旧探针>`可比较两版同样提前开书时的首屏交接：新版本空闲阶段真实FIRST/JUMP排版恰一次，点击不再次prepare；独立旧程序仍在点击排版。探针记录idle/click布局次数，`PN_FONT_STARTUP_PROFILE=1`输出阶段时间与池；这是主机测量，不能作TF或面板时间。`hot_host/immutable`检查重复准备不重排、布局完成后输入取消、非首屏保存后整帧恢复、显式回书首丢弃候选，以及接管后失卡不得呈现；读取核心prepared回执不代表显示成功。

再加`--paint-unshown`推进首屏正文分步绘制，独立旧基线保持仅提前排版。探针完整统计空闲绘制的原书/字体读取与FT_Load_Glyph（含RENDER标记），点击命中计数及三张全帧；不把绘制过程排除在idle计数之外。图片页保持前台渲染，预算不足允许停止可选准备并原路绘制。`hot_host/immutable`检查每步至多8节点、部分像素/取消回退、12个正文阶段分配故障后的完整帧回退、混合字号与两种阅读线、非首屏恢复/回书首及池策略/pin归还。

`test_local_menu_probe.py --prepare-books`在原17帧之后追加真实`app_main`的TXT/EPUB准备、1500ms门槛、菜单无额外字体IO、锁屏释放及一次正常OPEN显示，四实际字体均退出池/租约归零；不把内存中构造的已识别Continue选择当作已有阅读记录。此模式每款字体清空一次性容器的私有`/data/progress`，避免上一款实际OPEN写出的记录改变下一款冷菜单；原件和默认记录不动。`prepare_window`另检查真实SDL进程重开的首页空闲准备、冷开最终全帧及设置释放，固定窗口等待后必须看到真实ready/正文绘制完成/take日志，不以经过时间代替准备成功。这些入口已纳入`local-samples`/窗口回归，不替代面板计时。

像素测试可用`PN_SIM_STORAGE`固定传书页/关于页的容量显示，与`PN_SIM_CLOCK`同为显式显示输入；磁盘写入空间准入仍用真实statvfs，不受该值影响。密集导航专项固定此输入并保留全帧对照，以免测试自身或并行产物改变可用量；普通可见启动不设置它。前次未保留的差异帧仍不能据此追溯断言其原因。

新版探针另输出首屏后NEXT/PREVIOUS的`turn_io`，与冷开计数分开；`--compare-io`在前后探针均提供该行时也检查翻页原书IO不增及字体读取保持。旧探针缺少此行时不推断其翻页IO。

实体中间键在阅读正文中短按默认回主页（可配置 5 项动作）、长按 600ms 默认锁屏（可配置锁屏/菜单/排版/首页/关闭）；子页与弹窗长按仍保持返回/取消；排版/字体页短按保存成功才回原书。SDL用数字2或`key-home`模拟短按，用F10或`key-middle-long`模拟长按；此脚本别名不代替真实按住/释放资格测试。

```powershell
python tools/dev.py epub-sample --archive "build-dev/sim-library/piconano/books/05-章节目录与书签.epub" --all-resources
python tools/dev.py profile --archive "build-dev/sim-library/piconano/books/05-章节目录与书签.epub" --rounds 30
```

profile每次生成 `build-dev/profile/<随机ID>/` 隔离状态与summary.json；保留源书SHA、轮数、预算、后端、冷/热条件、失败计数和各阶段p50/p95/max。普通软件显示回调不测面板，OS缓存通常未受控。相同书/字体/布局/工具链对照，不能修改原书后宣称同样本提速。

真实设备控制器的主机诊断可在独立一次性容器运行`tools/test_local_foreground_open.py --binary build-host/device_menu_probe --output build-dev/foreground-profile --prepare-first`，并给容器传入`PN_OPEN_PROFILE=1`。夹具复制用户样本，比较加载期间提前准备后的完整首屏/翻页；`--baseline`可指定另一独立二进制做逐字节对照。`--scenarios`另覆盖取消、锁屏、换卡、USB、显示失败、错身份和多书切换。容器需全新`/sdcard`、`/data`，不要对用户挂载目录运行夹具。原`profile`入口仍调用同步开书，不能代替这个真实产品job入口。

设备诊断关注`epub.open.request/loading/first-frame`及`full-wall/trusted-wall/wait/max-step`，具体分步为`directory/identity/zip-finish/publication/metadata/state/fonts/sources`。2026-10-19本地诊断将`content.sha-read/update`和`storage.file-read/seek`改为阶段边界`diag_io`累计：calls为调用数、total_us为非重叠同类调用之和、max_us为最长单次、non_ok保留异常；空任务不输出，阶段不再输出重复堆/栈快照，按需在显示job间用heap命令采样。SHA读取回调可能含ZIP feed，不能把整个回调都当读卡时间；`idle.*`观察后台预算。墙钟、最长单步与嵌套子阶段不相加，IO汇总窗口可能包含随后的空闲校验；`diag_io`不能直接当逐次延迟分布。开书IO快照是本job累计值，汇总工具的`max_io`取最大值而非相加；截断/拼接记录排除，指定输出时旁存`.invalid.json`并报告损失数量，不能当完整日志。发布配置不输出新增高频诊断。首屏完整校验与图像质量保持，软件显示回执不是面板光学稳定；输入/显示使用esp_timer，不能将ESP日志前缀的绝对毫秒与其混算。

主机 `-Timing`/profile记录分类账本及阶段局部同时峰值；分类峰值不相加，嵌套耗时不重复相加。设备可单独用 `CONFIG_PN_PROFILE=y` 做诊断，但不自动刷机，默认发布配置关闭。诊断日志有测量成本；记录是否开启，池外堆和任务栈必须设备独立测量。

普通固件保留开书/SHA/页准备、显示reason、dirty/convert/power/scan/remember、queue/wait/receipt和关键保存分段；用来定位慢开书/翻页，不能只看总Present。热页软件和真实光学/电源性能分别比较，参考成绩及局限见[架构末节](ARCHITECTURE.md#性能利用与阅读优化)。

## 验证与开发收口

0.9 OTA源码的主机专项为 `ctest --test-dir build-host -R '^update' --output-on-failure`（`update`同源事务、`update_boot`真实启动端口的SDK替身、`update_ui`同源设置页）；默认`python tools/dev.py host`包含它们。`test_package_ota.py`用真实密码库覆盖逐字节篡改及错误密钥，`test_sync_gitee_release.py`另验证签名OTA附件与三个ZIP内的应用一致。固定IDF镜像已带cryptography48.0.1，原生Python需先 `python -m pip install -r tools/requirements-ota.txt`；未安装时不把签名测试跳过当验证成功。设备PSA/TLS及真正双槽/断电不能由主机替身替代。

国内分发工具独立复跑为 `python -m unittest discover -s tests/tools -p test_sync_gitee_release.py -v` 和 `python tools/sync_gitee_release.py --tag v0.8.0`；后者默认仅验证现有包，不连接设备、不上传。真实同步、匿名下载核验和 GitHub Actions 凭据配置见[安装与发布](INSTALLATION.md#gitee-国内分发)。这类分发/文档变更无需重新构建固件或重启产品模拟器。

`gfx_spans`以修改前逐点距离/混合为独立像素oracle，覆盖6000组裁剪/奇偶行距/灰阶/分数描边，另含实际屏幕大小卡片、退化半径与极端坐标；比较包括相邻半字节、行尾和边界保护。`settings_ui`检查兼容网络名快照更新不再提交相同画面。它们验证绘制等价与重复工作消除，不代表ESP32、TF或面板响应时间。

`settings_font`检查同池引擎移交、连续12次设置热打开零字体创建、冷/热完整像素一致、分配/取消/错池/呈现失败、压力回收、被违规填满的归还槽和最终零资源；`device_management`实际设备控制层另检查设置借用期间源交接和取消仍保留原页。`tools/test_local_settings_font.py --binary build-host/test_settings_font`已接入`local-samples`，逐款扫描用户TTF，独立复制后作为TF界面源检查，原件SHA保持，结果默认`build-dev/local-settings-font/`。这验证借用/缓存和像素，不把任意测试字体当真实鸿蒙系统资源验收。

`device_refresh`直接编译实际设备统计源码，检查全部65536组前后字节、八位计数的256种掩码、8192组混合像素字、阈值前后各一点、1/2/3字节未对齐及页脚/空/小脏区，并与冻结逐像素规则比较完整方案。无转白资格时传NULL目标抓意外读取。管理、列表/目录及无反馈资格入口仍用同一设备函数回归；这些是软件判断/内存访问验证，不代替面板扫描、残影或TF计时。

2026-10-14完整刷入批次仅改安装器/打包与文档，固件基于已发布0.6.6阅读修复源码。独立工作区从该基线完成两套IDF6.1构建/size、factory-data与22项Node/5项包Python；板级应用5026336B、20.11%槽余。既有149主机/32SDL为前批固件证据，本批没有重跑或重建产品可见界面。包、站点和离线ZIP逐文件SHA一致不代表设备迁移成功，实际备份恢复、刷入、复位与启动另验。

文档重组只跑文档/引用/归档校验及受影响工具测试，不为可逆文档修改重建固件。源码修改选择有意义的相关主机回归；阶段完成再全量host、SDL自动旅程和可见窗口。需要发行时按用户授权跑两套SDK构建/size，随后按[安装与发布](INSTALLATION.md)核对包与站点。没有刷入的构建不能称真机修复。

基线时间要写清：已发布 `0.6.5+766a137` 经146CTest/10Python/5Node、31SDL、17项安装器计划测试及两套固件构建。本页计数是历史证据，下一批以实际输出为准，不把“计数一致”当验收条件。

逐项真机验证方案、样本与长期矩阵见[开发指南](DEVELOPMENT_PLAN.md)。错误/失败/取消、资源关闭used/live=0、像素/位置一致性都需保留，不能把失败样本从统计中删掉。

USB界面可见演练程序为SDL构建的`pn_usb_preview`：空格切换准备/等待/连接/停止/失败/完成六态。它复用产品绘制，不枚举USB或读写TF。`device_usb`验证100次独占交接，`device_usb_board`用API替身编译真实板级出口，验证活动回调、延期写、PHY失败及重试；均不能替代真实电脑与设备测试。
0.6.6本批软件门：149项CTest、10项Python、5项网页与32项SDL通过；目录说明可见检查后修复为四行独立绘制，并补跑USB/版本/管理窗口三项。板级接口替身和真实USB、共享渲染和面板光学分别记录。


`root_navigation_window`以现有公开文本边界样本检查无松手已显示新页、跨页持有/滑出、内容滑入和孤立松手拒绝、四页往返完整像素、子页/失焦、两种反馈配置，以及扫描中释放后下一点击可用。`tap`检查共享按下所有权、多点/无效/两个空样本重置，`device_management`实际main检查底栏资格和过期空样本只释放不选择。脚本`close-window`发送真实窗口关闭（`quit`仍是返回键）；`race-nav:延迟毫秒:X:Y`在呈现中注入松手，仅用于软件竞争验证。它们不代替用户书库旅程、可见窗口或面板测速。


0.6.16的`cover_resident`边界与同名用户整库工具追加冷bind无封面文件读取/来源stat、逐轮最多一张PNCV、取消与USB读写隔离、最终像素及元数据对照；常驻封面命中仍复核来源。大JPEG窗口测试等待包含800ms解码安静期，不能把等待窗口长度当主机提取耗时或TF面板性能。`device_async`追加64次无恢复间隔的代次确认，睡眠适配覆盖11种通知/电平/共享中断/错误场景，用户书籍锁屏每书每字体16轮并检查扫描期间新旧电源事件；设备书库旅程追加每布局64次主页锁解锁。硬件均为端口替身，不能据此宣称真实短按成功率或待机功耗已验收。

2026-10-20首屏输入交接检查：`async`验证唯一暂存、确认前不交付/不取消、失败/换view/紧急导航丢弃、晚释放竞态；`device_async`以真实输入线程及SDK替身覆盖旧触点隔离、新点按去重、跨首屏确认的手势和左/右键语义。`recent_idle`用同源TXT/EPUB确认坏首屏不记历史、首屏/NEXT无近期记录写入、空闲延时/合并、IO失败限频/取消重试及退出保存屏障；`reader_recent`继续核对挂起/关闭前的真实记录。设备诊断的`Reader input ready t=`是首屏与模型均提交后的时刻，预备阶段的status body=1只代表可采集新手势，不能单独当首屏已确认；配合实际display回执与Reader action计数验证一次输入一次翻页。诊断合成触点仍不替代实体触控、光学或真实睡眠验收。

2026-10-20资源精简回归：`style`使用真实A/B日志逐个读取旧schema7 ID1..8，核对只有移除款的背景解析为无、其余非默认字段一致且日志序号/载荷不变，越界及坏版本继续拒绝。`builtin_art/reading_art`检查仅两个封面、ID0/4/7顺序、原生图/状态栏行带及旧ID白底，保留原图SHA。`style_ui`覆盖持久ID命令与画廊空位拒绝；SDL `reading_background_window`追加两种格式全部旧ID跨进程恢复、非默认排版及原日志字节不变。主机图片与冻结版本对照不是板级固件体积、面板或冷开耗时实测，正式构建发布须本批新确认。


## 页表单遍完整校验回归

`page_index_log`保留旧表/追加链、逐提交边界、短读、取消、坏CRC、重算CRC伪造、坏前缀、可信根及128KiB低内存检查。新增真实fread计数约束：重开186144B夹具时最终207996B，包含完整链与末尾窗口，不允许恢复“记录扫描+SHA整表再读”；冻结e127d62为392556B。比较的是端口字节量，不是TF耗时。`source_blocks_app_host/immutable`、`resume_app`、`bootstrap_entry_host/immutable`、`xhtml_pass`与SDL开书/续读/TF索引专项覆盖依赖安全重放和完整帧退路。

本批仅跑相关host10项、新I/O1项、SDL5项及两套构建；不冒充完整系统回归。真机仅最终有效单轮对现有基线，选书必须核对`Reader selected ... name=`；脚本串行执行，不能仅凭首次显示回执或截图位置认定目标已打开。缓存命中差异、预绘状态与扫描/补画时间须一并报告。
