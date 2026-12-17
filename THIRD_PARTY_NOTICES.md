# 第三方开源组件与许可证声明 (Third-Party Open-Source Notices)

本仓库遵循上游各开源组件的许可证条款，采用**按模块分立授权（Multi-License）**结构。分发或衍生修改本项目时，请保留对应目录及 `LICENSES/` 下的版权声明与协议文本。

| 模块路径 | 上游项目与版权方 | 适用许可证 | 许可证全文位置 |
| :--- | :--- | :--- | :--- |
| `source/*.c`, `source/*.h`, `source/*.s`（除下述单独列出文件外） | EZ-Flash Junior 1.06 Kernel & [`lukesau/ezgb`](https://github.com/lukesau/ezgb) | **Apache-2.0** | `LICENSES/LICENSE-APACHE-2.0.txt` |
| `source/font/hzk10_*.bin`, `source/font/hzk12_*.bin` 及工作台预览点阵 | [`TakWolf/fusion-pixel-font`](https://github.com/TakWolf/fusion-pixel-font) — Copyright (c) 2022 TakWolf（融合上游 `SIL OFL 1.1` 字源：Ark Pixel Font、BoutiqueBitmap9x9、Cubic 11、Galmuri） | **SIL OFL 1.1** | `LICENSES/LICENSE-OFL-1.1.txt` |
| `source/ff*.c`, `source/ff.h`, `source/ffconf.h`, `source/diskio.*`, `source/ccsbcs.c`, `source/cc936_zh.c` | Elm-Chan FatFs R0.11a — Copyright (C) 2014-2015 ChaN | **FatFs License**（类 BSD） | `LICENSES/LICENSE-FATFS.txt` |
| `source/drawing.s` | [`gbdk-2020/gbdk-2020`](https://github.com/gbdk-2020/gbdk-2020) — Jon Fuge & GBDK Team | **GPL-2.0-only WITH linking-exception** | `LICENSES/LICENSE-GBDK-GPL2-EXCEPTION.txt` |
| `source/font12*`（英文构建分支引用） | [`sunaku/tamzen-font`](https://github.com/sunaku/tamzen-font) — Suraj N. Kurapati & Scott Fial | **Tamzen / Tamsyn License** | `LICENSES/LICENSE-Tamzen.txt` |
| `workbench/EZJ四合一像素工作台.html`（前端界面、转换器与钩子预检代码） | `ezgb-mod-zhcolor-pro` Contributors | **MIT License** | `LICENSES/LICENSE-MIT.txt` |
| `workbench/` 内嵌 `.gbm` CGB 2× 音频回放循环 | [`jbshelton/GBAudioPlayerV3`](https://github.com/jbshelton/GBAudioPlayerV3) — Copyright (c) 2022 Jackson Shelton | **MIT License** | `LICENSES/LICENSE-MIT.txt` |
| `workbench/` 内嵌 1,611 款金手指数据库载荷 (`CHT_DB_GZ_B64`) 及导出的 `.json/.cht` 合集 | [`libretro/libretro-database`](https://github.com/libretro/libretro-database) (`cht/Nintendo - Game Boy` & `Game Boy Color`) | **CC-BY-SA-4.0** | `LICENSES/LICENSE-CC-BY-SA-4.0.txt` |

## 字体使用附加说明（SIL Open Font License 1.1）

内核 `source/font/` 中的中文点阵文件编译转换自 [TakWolf/fusion-pixel-font（缝合像素字体）](https://github.com/TakWolf/fusion-pixel-font)。依据 `SIL OFL 1.1` 条款：
- 允许将字库点阵捆绑、嵌入本固件或软件中免费或随硬件分发；
- 不得将字库点阵文件本身单独拆出标价售卖；
- 对字库点阵本身的任何衍生修改仍受 `SIL OFL 1.1` 约束，且不得使用上游保留字体名称作为衍生字体主名称对外发布。

## 非官方项目与商标声明 (Unofficial Project & Trademark Disclaimer)

本项目为独立开源硬件爱好者开发的第三方非官方定制内核与离线转换工具，**与 Nintendo Co., Ltd.（任天堂株式会社）及 EZ-Flash 官方团队不存在任何隶属、合作、授权或背书关系**。

- `Game Boy`、`Game Boy Color`、`Game Boy Advance` 为 Nintendo Co., Ltd. 的注册商标。
- 本仓库**不包含、不提供、亦不分发任何受版权保护的商业游戏 ROM、BIOS 镜像、商业音乐采样或受版权保护的游戏美术素材**。请仅将本内核与配套工具用于您合法拥有版权的自制软件（Homebrew）或个人合法备份。

## 全 AI 制作透明度声明 (100% AI-Generated Disclosure)

除上述上游第三方开源组件外，本仓库新增的定制内核代码、`workbench/EZJ四合一像素工作台.html`、原创示例游戏《星河战隼》及文档均为个人兴趣驱动下的全 AI 制作（100% AI-Generated）产物，按各模块对应开源协议开放共享，按“原样（AS IS）”提供且不提供长期维护。
