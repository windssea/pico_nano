# PicoNano 只读 TF 探针

独立项目，适用于当前 ESP32-S3 板卡的 1 位 SDMMC 接线。使用 ESP-IDF 6.1 的纯 RAM 构建，关闭 SDIO、控制台和异常自动重启。没有 VFS/FatFs 挂载、MSC、产品入口、NVS 或应用迁移。不操作屏幕、PMU、校准或波形。

## 先离线核验

在已激活的 IDF 环境运行，下列命令只构建和离线测试。

```sh
cc -std=c11 -Wall -Wextra -Werror -o /tmp/pn-ro-allow test_allow.c
/tmp/pn-ro-allow
python3 test_archive.py
idf.py -B /tmp/pn-ro -DIDF_TARGET=esp32s3 -DSDKCONFIG=/tmp/pn-ro/sdkconfig build
xtensa-esp32s3-elf-nm -n /tmp/pn-ro/pn_tf_ro.elf
xtensa-esp32s3-elf-objdump -d /tmp/pn-ro/pn_tf_ro.elf
```

IDF 的纯 RAM 配置默认略去 SD 驱动依赖的缓存 API。项目直接编译 SDK 随附的 HAL 和同步实现，未替换成忽略错误的空函数。必须检查实际生成的 sdkconfig、分段地址、符号及反汇编。只允许内部 IRAM、DRAM 和 RTC 数据段。设备申请经 `sdmmc_host_do_transaction` 跳转到 `__wrap_sd_host_slot_do_transaction`，后者按 CMD/ACMD、方向、长度和参数检查，拒绝所有向卡输出数据的命令、写扇区、擦除、锁卡及未知指令。仅允许 1 位、默认速度、SD 存储卡。出现拒绝或协商失败时停止，不切换到可写接口。

## 现场边界

此镜像不能写入 Flash。使用前需在板子空闲时核实端口、硬件身份、固件和当前整片 Flash 备份，单独判断复位风险。只通过芯片 ROM 的 `load-ram` 机制加载，禁用 stub，禁止加载完成后自动硬复位。主机串口关闭 DTR/RTS，停用自动重连和其他串口消费者。只有收到显式初始化命令才启用 SD。复位会退出探针并可能启动原产品，产品并非只读。若原卡损坏、正在写入或不能保证稳定供电，应先关机隔离原卡。

在已核实的本机串口会话中，`reader.Reader(port).request(0)` 只探测。将同一个 Reader 传给 `archive.capture(reader, destination)`，目标为本机不存在的新目录。采集支持单分区、双 FAT、簇边界对齐的 FAT32。按每次最多 8 扇区请求，CRC32 检查分帧，另一次由设备读取并计算 SHA-256。保存 MBR、保留区、双 FAT 和所有非空分配项含未引用簇。完成前再核对元数据，`archive.verify(directory)` 可离线重读。目录无 `complete.json` 时不能只凭文件存在判定完成。文件树链、交叉链接、关键用户文件和来源比对需另做语义检查。

备份包含用户文件与可能的私有残留。仅存放在受控的本地目录，不得提交、上传或记录用户文件名。结果不是未分配扇区的取证镜像。恢复时可在空白本地镜像中写入 metadata.bin，再按 manifest.jsonl 中的首簇和簇数将 verified 文件放在 `(data + (首簇 - 2) * spc) * 512` 偏移；分离目录簇版本还需按同一公式放置 `dir-簇号`。不要直接覆盖原卡。
