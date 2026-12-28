# Linux 主题制作与安装

T-Display CM0、uConsole 和 Cardputer Zero 可以使用同一套主题的美术素材。每种设备都有独立的 JSON 源和签名包。安装器根据签名内的设备标识筛选，不能通过改文件名或修改窗口尺寸跨环境安装。出厂外观由 Linux 应用自带。Dispatch 950 仍然是 Pager 专属主题。

| 设备 | 目标标识 | 默认画面 | 布局契约路由数 |
| --- | --- | --- | --- |
| T-Display CM0 | `linux_t_display_cm0` | 1232 × 568 | 62 |
| uConsole | `linux_uconsole` | 1024 × 576 | 62 |
| Cardputer Zero | `linux_cardputer_zero` | 320 × 170 | 61 |

桌面版 LVGL 使用 [CM0](../../../../boards/t_display_cm0/device.conf) 或 [uConsole](../../../../boards/uconsole/device.conf) 的 `device.conf`。沿用老配置时要补上表中的 `theme_target`，如 `theme_target=linux_uconsole`。没有该字段时保留出厂外观，不展示其他设备的包。Zero 和 uConsole 专用应用自行绑定设备。两种 uConsole 前端共享安装目录，工作区和可见功能仍由各自前端决定。契约路由数不能当作实测页面数。

## 直接体验已有主题

在仓库根目录使用 Python 3.10 或更高版本，安装 Pillow 和 cryptography。Linux 应用的 CMake 工程会构建 `trailmate-theme`，需要 OpenSSL 开发库。以下命令假定工具在 PATH 内。使用同一终端启动应用，重启时沿用同一个测试目录。

```sh
export TRAIL_MATE_THEME_HOME="$(mktemp -d)"
python3 -B tests/theme_linux/prepare.py "$TRAIL_MATE_THEME_HOME"
profile=linux_cardputer_zero
trailmate-theme --profile "$profile" list
```

测试程序在内存中生成临时签名密钥，只落盘公钥和 12 个包。每个环境应当只看到四款可安装主题。测试公钥不能用作生产信任根。

| 主题源码 | 主菜单 A | 地图 | 星空图 | 收件箱 |
| --- | --- | --- | --- | --- |
| [Term](../../../../themes/official/trailmate.term/linux/) | 终端网格 | 终端工具条 | 终端视图 | 终端列表 |
| [Bluegum Picnic](../../../../themes/community/bluegum.picnic/linux/) | 横向图标带 | 浮动按钮 | 检视 | 预览 |
| [Grove Quest](../../../../themes/community/grove.quest/linux/) | 分页物品栏 | 工具面板 | 观测范围 | 卡片 |
| [Wasteland RAD-09](../../../../themes/community/wasteland.rad09/linux/) | 命令列表 | 侧栏 | 信号列表 | 明细列表 |

上表列出共享界面的主布局意图。专用 uConsole 画布用自身的工作区实现相应操作。打开共享界面的 **Extensions → Theme → Uninstalled**，或专用 uConsole 的 **Extensions → Themes → Uninstalled**。选中可用包，确认安装，选择 A 或 B 布局，确认后重新启动应用。想卸载受保护的主题，先恢复默认，退出使用该包的所有实例，再次打开扩展页并卸载。卸载会移除已安装副本，保留原安装文件，因此主题还可以再次安装。

下面的命令与应用使用同一套安装逻辑。每条命令都会重新启动一个进程，`status` 显示此时新进程加载的外观。正在运行的应用会保留当前画面和图标，直到退出。

```sh
trailmate-theme --profile "$profile" install trailmate.term@3.0.0
trailmate-theme --profile "$profile" activate trailmate.term@3.0.0 alternate
trailmate-theme --profile "$profile" status
trailmate-theme --profile "$profile" restore
trailmate-theme --profile "$profile" remove trailmate.term@3.0.0
```

## 用 AI 制作独立主题

把 [第 21 章](21-AI-制作第三方主题扩展.md) 的任务书、[设计字段](../../../../themes/DESIGN.md)、下列命令生成的契约和样板目录一起交给 AI。Linux 使用 `theme_linux.py`。ESP 的 `.tmt`、SD 索引和 FFat 镜像不能直接用于 Linux。

```sh
python3 -B scripts/theme_linux.py sdk --out /tmp/linux-theme-sdk.json
python3 -B scripts/theme_linux.py init --id ridge.night --menu rail --out /tmp/ridge
profile=linux_uconsole
src="/tmp/ridge/linux/$profile/theme.json"
python3 -B scripts/theme_linux.py check --source "$src" --profile "$profile"
```

- 默认生成三个设备目录。若只做部分设备，可重复指定 `--profile`。保持目录名、JSON 的 `profile` 和打包参数相同。
- 作者提供唯一的小写 ID 和数字三段版本号。`builtin.` 前缀保留给应用。更新内容时发布新版本。同一版本不能用新文件覆盖已安装包。
- `native` 继承原生绘制方式，`console` 使用终端绘制方式，`custom` 提供独立设计。分别设置主菜单、焦点和按下反馈、卡片轮廓与边框、地图控件、对话气泡及可用的交互方式。逐页核对布局 A 和 B，保留固定控件、插槽、告警和返回操作。
- `custom` 需要主题根目录 `images/1.png` 到 `40.png`，可额外提供 64 × 64 的 `hero.png`。每个编号和尺寸见导出的 `images`。先检查 Zero 上按键、长文本、无定位和空列表，再看大屏宽度及缩放。
- 新包仅包含数据。作者不能通过脚本、原生库或设备命令改变业务行为。

## 签名、分发和故障处理

由签名方在仓库外保管 Ed25519 私钥。设备管理员独立核验对应公钥后，放入主题根目录的 `trusted.pem`。不要让安装包自行提供信任根。生产环境使用当前用户的 `${XDG_DATA_HOME:-$HOME/.local/share}/trailmate/themes`，也可用绝对路径 `TRAIL_MATE_THEME_HOME`。以下示例的最后两条命令在设备上执行，需先将已验证的文件传到相应路径。

```sh
python3 -B scripts/theme_linux.py pack --source "$src" --profile "$profile" --private-key "$PRIVATE_KEY" --out /tmp/offers
pkg="/tmp/offers/ridge.night-1.0.0-$profile.tmtl"
python3 -B scripts/theme_linux.py verify --profile "$profile" --public-key "$PUBLIC_KEY" --package "$pkg"
trailmate-theme --profile "$profile" offer "$pkg"
trailmate-theme --profile "$profile" list
```

`<根目录>/<profile>/available/` 保存安装来源，`installed/` 保存安装副本。每个目录最多扫描前 256 个目录项。完整签名覆盖目标、ID、版本、布局和图标。安装与启用都会重新读取并核对用户看到的包摘要。跨设备、签名无效、文件名错误或布局不合法的包不进入列表。启动时找不到所选包、选择记录损坏或校验失败会回到默认外观。可用 `restore` 重置记录。损坏的已安装副本要在退出应用后隔离，再从可信来源安装。

[英文格式说明与测试命令](../../../../themes/LINUX.md)列出了包结构和可复现的离线测试。桌面截图不能证明 Linux 掌机上的物理按键、显示延迟和功耗达标。
