# LightRuler

**Windows 屏幕亮度调节工具** — 单 exe 常驻托盘，支持 WMI/DDC/Gamma 三通道调光、护眼色温与定时自动调光。

**A Windows screen brightness tool** — tray-resident single exe with WMI / DDC/CI / gamma-ramp dimming, eye-care color temperature, and scheduled auto-dimming.

[Download](https://github.com/jianglinbin/LightRuler/releases) · 系统要求：Windows 10 1809+ / Windows 11（x64）

## 功能特性

- **三通道调光，按显示器能力自动选择**
  - `WMI`：笔记本内建屏（背光）
  - `DDC/CI`：外接显示器硬件调光（不改变色彩，画质无损）
  - `Gamma ramp`：不支持 DDC 的屏幕走显卡伽马软调，同样覆盖输入法与全屏游戏窗口
- **单滑块分区映射**：0–50% 软调、50–100% 硬件，一块滑块覆盖全范围；各屏按能力自动映射，无失效区间
- **深调解锁（可选）**：托盘「设置 → 解锁 Gamma 深调」写入 `GdiICMGammaRange=256` 并重启后，软调下限从 50% 扩展到 10%
- **显示器即插即用**：显示器晚开机/后接入时 1 秒内自动升级为硬件通道，亮度语义自动换算、不跳变
- **护眼模式**：3400K–6500K 色温条，独立于亮度调节
- **定时自动调光**：时间表规则 + 平滑渐变过渡
- **全局热键**：增/减/重置，1% 步进，长按连续调节
- **开机自启 / 单实例**：二次启动激活已有实例
- **托盘动态图标**：太阳光线按当前亮度比例点亮

## 使用说明

1. 启动后常驻托盘（橙色太阳图标），单击托盘弹出滑块面板。
2. 拖动滑块或使用全局热键调节亮度；每台显示器一行，标签实时显示「软调节 / 硬调节」。
3. 右键托盘：设置（外观 / 开机自启 / 护眼 / 解锁 Gamma 深调）、退出。
4. 配置自动保存于 `%LOCALAPPDATA%\LightRuler\`。

### 深调说明

GDI 默认拒绝把 Gamma ramp 压暗到 50% 以下（系统安全限制）。如需更深的软调亮度，通过托盘菜单解锁（需管理员权限、写注册表并重启一次生效）；解锁后滑块 0% 对应约 10% 屏幕亮度。HDR 开启时 Windows 忽略 Gamma ramp，此时软调无效，属系统行为。

## 从源码构建

```
cmake -B build -A x64
cmake --build build --config Release
```

要求：Visual Studio 2019+（MSVC x64，C++20）。产物为 `build\Release\lightruler.exe` 单文件。

## License

MIT — 见 [LICENSE](LICENSE)
