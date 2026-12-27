# 用 AI Agent 烧录 Wildone Nipple Dome 第三方控制器

用支持本地终端和 USB 串口访问的 AI Agent 打开仓库根目录。用数据线连接控制器，然后发送这段话。

> 请按 AGENTS.md 帮我编译并烧录当前仓库的 Wildone Nipple Dome 第三方控制器固件。先确认 ESP-IDF 版本、芯片和串口，写入后检查启动日志，告诉我是否出现 Advertising UFO-TW。

如果已经知道串口，可以在请求里补上端口名，例如 `COM5`。如果 Agent 无法区分多个设备，按提示拔插一次控制器，让它对比端口变化。

## 烧录固件

1. 安装 ESP-IDF v6.1.1。Windows 打开对应版本的 ESP-IDF 终端。macOS 或 Linux 在终端执行 `source "$IDF_PATH/export.sh"`，其中 `IDF_PATH` 指向 ESP-IDF 安装目录。
2. 从仓库根目录进入固件工程，确认版本并编译。首次构建会读取默认配置，目标芯片为 `esp32c3`。

   ```sh
   cd src
   idf.py --version
   idf.py build
   ```

3. 用支持数据传输的 USB 线连接控制器。对比插拔前后的串口列表，找出新增端口。Windows 在设备管理器查看「端口（COM 和 LPT）」，macOS 在终端运行 `ls /dev/cu.*`，Linux 运行 `ls /dev/ttyACM* /dev/ttyUSB*`。
4. 在 `src` 目录执行以下命令，将 `COM5` 换成实际端口，例如 `/dev/cu.usbmodem1101` 或 `/dev/ttyACM0`。

   ```sh
   idf.py -p COM5 flash monitor
   ```

5. 写入成功后，等待重启日志出现 `Advertising UFO-TW`。按 `Ctrl+]` 退出监视器。

如果连接超时，先关闭占用串口的软件。若控制板有 BOOT 和 RESET 键，按住 BOOT，短按 RESET，再松开 BOOT，重新确认串口后重试。


## Agent 自动安装 ESP-IDF

用户要求烧录时，先检查 `idf.py --version`，优先复用已有的 v6.1.1。检查 `IDF_PATH` 和用户目录下的 `esp`。缺少 Git 或 Python 3 时用本机包管理器安装，例如 Homebrew、apt 或 winget。Ubuntu 可执行 `sudo apt install -y git python3 python3-venv python3-pip build-essential`。

按系统逐条执行以下命令，确认每步成功再继续。已有同版本源码时跳过克隆，必要时执行 `git submodule update --init --recursive`。已有工具时直接加载环境。目录被其他版本占用时另选空目录。

### macOS / Linux（Bash）

```bash
sdk="$HOME/esp/esp-idf-v6.1.1"
mkdir -p "$HOME/esp"
git clone --branch v6.1.1 --recursive https://github.com/espressif/esp-idf.git "$sdk"
cd "$sdk"
./install.sh esp32c3
source ./export.sh
idf.py --version
```

### Windows（PowerShell）

```powershell
$sdk = Join-Path $HOME 'esp/esp-idf-v6.1.1'
New-Item -ItemType Directory -Force (Join-Path $HOME 'esp') | Out-Null
git clone --branch v6.1.1 --recursive https://github.com/espressif/esp-idf.git $sdk
Set-Location $sdk
.\install.ps1 esp32c3
. .\export.ps1
idf.py --version
```

确认版本后，在同一终端返回仓库根目录，继续编译和烧录。若每次命令都启动新终端，先重新加载环境。遇到网络或权限错误时排查并重试，需要系统授权时请求授权后继续。

[Espressif 工具安装说明](https://docs.espressif.com/projects/esp-idf/en/latest/esp32c3/api-guides/tools/idf-tools.html)

## Agent 执行步骤

1. 仅在用户明确要求烧录时写入设备。先阅读 [固件说明](src/README.md)，在仓库的 `src` 下执行命令。
2. 检查 `idf.py --version`。优先加载本机已有的 ESP-IDF v6.1.1 环境。若缺少 SDK，按上文自动安装并加载环境。
3. 检查 `sdkconfig.defaults` 和已有的 `sdkconfig`，确认目标为 `esp32c3`。保留用户配置。若目标冲突，先确认配置再继续。执行 `idf.py build`，编译失败时先排查错误。
4. 枚举串口，结合用户指定端口或插拔变化识别控制器。用 `esptool --port PORT chip-id` 检查芯片，将 PORT 替换为实际端口。目标不明确或芯片不匹配时暂停写入。
5. 执行 `idf.py -p PORT flash`，检查退出状态和写入校验结果。无需全盘擦除。连接超时可按 README 的步骤进入下载模式，重新识别端口后重试。
6. 执行 `idf.py -p PORT monitor`，观察启动日志，必要时请用户短按复位键。看到 `Advertising UFO-TW` 后按 `Ctrl+]` 退出。若约 30 秒仍未看到广播日志，退出监视器并报告实际输出。
7. 汇报端口、编译结果、写入校验和启动日志。分别说明哪些步骤已完成，哪些还需验证。
