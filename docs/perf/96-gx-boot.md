# RK5E01 · GX 覆盖报告

输入　`disc/DATA/sys/main.dol`　`local/RK5E01-functions.txt`　`disc/DATA/files`　`captures/boot-120.keyfifo`

采集提前结束，已核对到记录的停止位置。原因为 `trace limit`。

每行分别统计直接调用位置、资源记录和 FIFO 绘制或复制命令。同一记录内去重。静态命中不代表可达，FIFO 命中也不证明像素正确。已测试表示有对应的合成用例。

| 状态 | 功能 | DOL | 资源 | FIFO |
| --- | --- | ---: | ---: | ---: |
| 动态参数 | BRLYT 自动生成 TEV | 0 | 3400 | 0 |
| 动态参数 | GXBegin | 28 | 0 | 0 |
| 动态参数 | GXInitTexObj | 51 | 0 | 0 |
| 动态参数 | GXSetBlendMode | 4 | 0 | 0 |
| 动态参数 | GXSetNumIndStages | 2 | 0 | 0 |
| 动态参数 | GXSetNumTevStages | 6 | 0 | 0 |
| 动态参数 | GXSetTevAlphaOp | 4 | 0 | 0 |
| 动态参数 | GXSetTevColorOp | 4 | 0 | 0 |
| 动态参数 | GXSetTevSwapMode | 2 | 0 | 0 |
| 动态参数 | GXSetTexCoordGen2 | 4 | 0 | 0 |
| 已实现待验证 | TEV 3 级 | 3 | 124 | 0 |
| 已实现待验证 | TEV 4 级 | 1 | 370 | 0 |
| 已实现待验证 | TEV 5 级 | 0 | 52 | 0 |
| 已实现待验证 | 法线纹理坐标 | 0 | 507 | 0 |
| 已实现待验证 | 纹理 C8 (9) | 0 | 146 | 0 |
| 已实现待验证 | 纹理 I8 (1) | 0 | 1601 | 0 |
| 已实现待验证 | 纹理 IA4 (2) | 0 | 180 | 0 |
| 已实现待验证 | 纹理 IA8 (3) | 1 | 280 | 0 |
| 已实现待验证 | 纹理 RGB5A3 (5) | 0 | 1094 | 0 |
| 已测试 | GX_LINES | 2 | 0 | 0 |
| 已测试 | GX_LINESTRIP | 2 | 0 | 0 |
| 已测试 | GX_POINTS | 1 | 0 | 0 |
| 已测试 | GX_QUADS | 25 | 0 | 690 |
| 已测试 | GX_TRIANGLEFAN | 0 | 86509 | 0 |
| 已测试 | GX_TRIANGLES | 0 | 3028 | 0 |
| 已测试 | GX_TRIANGLESTRIP | 26 | 38899 | 0 |
| 已测试 | TEV 1 级 | 46 | 4294 | 659 |
| 已测试 | TEV 2 级 | 8 | 5812 | 31 |
| 已测试 | TEV 6 级 | 1 | 6 | 0 |
| 已测试 | TEV 7 级 | 0 | 6 | 0 |
| 已测试 | TEV 偏移 | 0 | 79 | 0 |
| 已测试 | TEV 减法 | 0 | 8 | 0 |
| 已测试 | TEV 加法 | 132 | 10664 | 690 |
| 已测试 | TEV 纹理通道交换 | 0 | 6 | 0 |
| 已测试 | XFB 复制 | 0 | 0 | 120 |
| 已测试 | 位置纹理坐标 | 0 | 1 | 0 |
| 已测试 | 加法混合 | 49 | 10073 | 339 |
| 已测试 | 纹理 C4 (8) | 0 | 204 | 0 |
| 已测试 | 纹理 CMPR (14) | 2 | 4471 | 0 |
| 已测试 | 纹理 I4 (0) | 1 | 4155 | 113 |
| 已测试 | 纹理 RGB565 (4) | 1 | 112 | 0 |
| 已测试 | 纹理 RGBA8 (6) | 1 | 4048 | 113 |
| 已测试 | 逐顶点纹理矩阵索引 | 0 | 211 | 0 |
| 已测试 | 间接纹理坐标回绕 | 0 | 7 | 0 |
| 已测试 | 间接纹理矩阵偏移 | 0 | 12 | 0 |
| 已测试 | 间接纹理级已启用 | 1 | 13 | 0 |
| 已测试 | 顶点纹理坐标 | 58 | 12482 | 226 |

## 输入统计

- BRLYT　206
- BRLYT 材质　5407
- BRRES　2331
- DOL 直调 · GXBegin　84
- DOL 直调 · GXClearVtxDesc　70
- DOL 直调 · GXInit　1
- DOL 直调 · GXInitFifoBase　1
- DOL 直调 · GXInitTexCacheRegion　3
- DOL 直调 · GXInitTexObj　57
- DOL 直调 · GXInitTlutRegion　2
- DOL 直调 · GXLoadPosMtxImm　58
- DOL 直调 · GXLoadTexObj　52
- DOL 直调 · GXSetAlphaCompare　40
- DOL 直调 · GXSetAlphaUpdate　23
- DOL 直调 · GXSetBlendMode　66
- DOL 直调 · GXSetCPUFifo　1
- DOL 直调 · GXSetChanCtrl　78
- DOL 直调 · GXSetColorUpdate　23
- DOL 直调 · GXSetCullMode　52
- DOL 直调 · GXSetCurrentMtx　55
- DOL 直调 · GXSetGPFifo　1
- DOL 直调 · GXSetLineWidth　4
- DOL 直调 · GXSetMisc　1
- DOL 直调 · GXSetNumChans　56
- DOL 直调 · GXSetNumIndStages　47
- DOL 直调 · GXSetNumTevStages　65
- DOL 直调 · GXSetNumTexGens　61
- DOL 直调 · GXSetTevAlphaIn　83
- DOL 直调 · GXSetTevAlphaOp　69
- DOL 直调 · GXSetTevColorIn　83
- DOL 直调 · GXSetTevColorOp　71
- DOL 直调 · GXSetTevDirect　66
- DOL 直调 · GXSetTevOp　21
- DOL 直调 · GXSetTevOrder　117
- DOL 直调 · GXSetTevSwapMode　50
- DOL 直调 · GXSetTexCoordGen2　62
- DOL 直调 · GXSetVtxAttrFmt　150
- DOL 直调 · GXSetVtxDesc　154
- DOL 直调 · GXSetZCompLoc　24
- DOL 直调 · GXSetZMode　50
- FIFO 绘制包　690
- GFA　2342
- MDL0　3265
- MDL0 材质　8657
- MDL0 网格　14588
- TEX0　14282
- TPL 图像　2009
- U8　62
- 回放展开命令字节　482126

## FIFO 常用寄存器组合

记录 5 种，列出次数最多的 20 种。超出容量后未归类的绘制包共 0 个。

| 绘制包 | GENMODE | 混合 | 透明度测试 | 各级 TEV 颜色/透明度 |
| ---: | --- | --- | --- | --- |
| 349 | 000010 | 0004A4 | 3F0000 | 08FFFA/08FFD0 |
| 195 | 000011 | 00F4BD | 3F0000 | 08248F/082A70 |
| 113 | 000010 | 0034BD | 3F0000 | 08F4AF/08EAF0 |
| 31 | 000411 | 00F4BD | 3F0000 | 08248F/082A70 08F0AF/08E2F0 |
| 2 | 004010 | 0004A4 | 3F0000 | 08FFFA/08FFD0 |

## 首次命中位置

- BRLYT 自动生成 TEV　`env/Common/Album.gfa/Album.arc/AlbumBG.brlyt / Text_00`
- GXBegin　`GXBegin @ 0x8013C8B0`
- GXInitTexObj　`GXInitTexObj @ 0x800299B4`
- GXSetBlendMode　`GXSetBlendMode @ 0x8037F8B0`
- GXSetNumIndStages　`GXSetNumIndStages @ 0x80711C8C`
- GXSetNumTevStages　`GXSetNumTevStages @ 0x803801BC`
- GXSetTevAlphaOp　`GXSetTevAlphaOp @ 0x80380350`
- GXSetTevColorOp　`GXSetTevColorOp @ 0x803802E0`
- GXSetTevSwapMode　`GXSetTevSwapMode @ 0x80711688`
- GXSetTexCoordGen2　`GXSetTexCoordGen2 @ 0x807112F0`
- TEV 3 级　`GXSetNumTevStages @ 0x80243898`　`bggimmick/N_EFtorch_01.gfa/EFtorch_01.brres +0x180 / 材质 +0x6EC`
- TEV 4 级　`GXSetNumTevStages @ 0x8062A964`　`bggimmick/crown00.gfa/crown00.brres +0x1E0 / 材质 +0xAC4`
- TEV 5 级　`chara/boss/BOSS01.gfa/BOSS01.brres +0x7C0 / 材质 +0x47E0`
- 法线纹理坐标　`bggimmick/aurora00.gfa/aurora00.brres +0x100 / 材质 +0x6E4`
- 纹理 C8 (9)　`bggimmick/N_EFtorch_01.gfa/EFtorch_01.brres / TEX0 +0x2920`
- 纹理 I8 (1)　`bggimmick/N_cloud01.gfa/N_cloud01.brres / TEX0 +0x2580`
- 纹理 IA4 (2)　`chara/boss/BOSS03_BULLET20.gfa/BOSS03_BULLET20.brres / TEX0 +0x776C0`
- 纹理 IA8 (3)　`GXInitTexObj @ 0x80685728`　`bggimmick/NOball01.gfa/NOball01.brres / TEX0 +0x1920`
- 纹理 RGB5A3 (5)　`bggimmick/N_Butterfly00.gfa/N_Butterfly00.brres / TEX0 +0x10A0`
- GX_LINES　`GXBegin @ 0x806FFC24`
- GX_LINESTRIP　`GXBegin @ 0x802EB604`
- GX_POINTS　`GXBegin @ 0x8074229C`
- GX_QUADS　`GXBegin @ 0x800F0620`　`XFB #2 包 #432 GENMODE=004010`
- GX_TRIANGLEFAN　`bggimmick/NOball01.gfa/NOball01.brres +0xE0 / 网格 +0xBC0 包 +0x160`
- GX_TRIANGLES　`bggimmick/NOball01.gfa/NOball01.brres +0xE0 / 网格 +0xBC0 包 +0x430`
- GX_TRIANGLESTRIP　`GXBegin @ 0x800297CC`　`bggimmick/N_Butterfly00.gfa/N_Butterfly00.brres +0x100 / 网格 +0xD20 包 +0x160`
- TEV 1 级　`GXSetNumTevStages @ 0x8002969C`　`bggimmick/N_Butterfly00.gfa/N_Butterfly00.brres +0x100 / 材质 +0x550`　`XFB #2 包 #432 GENMODE=004010`
- TEV 2 级　`GXSetNumTevStages @ 0x801694C8`　`bggimmick/NOball01.gfa/NOball01.brres +0xE0 / 材质 +0x3E0`　`XFB #8 包 #2153 GENMODE=000411`
- TEV 6 级　`GXSetNumTevStages @ 0x800F00D8`　`chara/boss/BOSS03.gfa/BOSS03.brres +0xAC0 / 材质 +0x1C28`
- TEV 7 级　`env/Common/InGameCommon.gfa/InGameCommon.arc/GamePauseInfo.brlyt / T00_PicGray`
- TEV 偏移　`chara/env/PGW/PGW10008.gfa/PGW10008.brres +0x280 / 材质 +0x3A20`
- TEV 减法　`chara/new_player/PLAY01.gfa/PLAY01.brres +0x2F00 / 材质 +0x39C`
- TEV 加法　`GXSetTevColorOp @ 0x800296F8`　`bggimmick/NOball01.gfa/NOball01.brres +0xE0 / 材质 +0x3E0`　`XFB #2 包 #432 GENMODE=004010`
- TEV 纹理通道交换　`env/Common/InGameCommon.gfa/InGameCommon.arc/GamePauseInfo.brlyt / T00_PicGray`
- XFB 复制　`包 #283 BP 52=004803`
- 位置纹理坐标　`gimmick/StageSelect_036.gfa/stsel036.brres +0x440 / 材质 +0x2880`
- 加法混合　`GXSetBlendMode @ 0x80029780`　`bggimmick/N_Butterfly00.gfa/N_Butterfly00.brres +0x100 / 材质 +0x550`　`XFB #8 包 #2080 GENMODE=000010`
- 纹理 C4 (8)　`chara/boss/BOSS03_BULLET21.gfa/BOSS03_BULLET21.brres / TEX0 +0x26540`
- 纹理 CMPR (14)　`GXInitTexObj @ 0x801B6F40`　`bggimmick/N_Dandelion00.gfa/N_Dandelion00.brres / TEX0 +0x52C0`
- 纹理 I4 (0)　`GXInitTexObj @ 0x80641E60`　`bggimmick/N_Dandelion00.gfa/N_Dandelion00.brres / TEX0 +0x4A80`　`XFB #8 包 #2219 GENMODE=000011`
- 纹理 RGB565 (4)　`GXInitTexObj @ 0x800DC4A0`　`chara/boss/BOSS01.gfa/BOSS01.brres / TEX0 +0x39500`
- 纹理 RGBA8 (6)　`GXInitTexObj @ 0x8017EE30`　`bggimmick/N_Butterfly00.gfa/N_Butterfly00.brres / TEX0 +0x14E0`　`XFB #8 包 #2153 GENMODE=000411`
- 逐顶点纹理矩阵索引　`gimmick/cloth_fastner_01.gfa/cloth_fastner_01.brres +0x3720 / 网格 +0x1D80 包 +0x1F8`
- 间接纹理坐标回绕　`chara/new_player/PLAY01.gfa/PLAY01.brres +0x2F00 / 材质 +0x39C`
- 间接纹理矩阵偏移　`chara/boss/BOSS01_BULLET00.gfa/BOSS01_BULLET00.brres +0x200 / 材质 +0x92C`
- 间接纹理级已启用　`GXSetNumIndStages @ 0x8073ADC8`　`chara/boss/BOSS01_BULLET00.gfa/BOSS01_BULLET00.brres +0x200 / 材质 +0x92C`
- 顶点纹理坐标　`GXSetTexCoordGen2 @ 0x800296B8`　`bggimmick/NOball01.gfa/NOball01.brres +0xE0 / 材质 +0x3E0`　`XFB #8 包 #2153 GENMODE=000411`

## 静态缺口与待跟踪调用

- GXInitTexObj　`GXInitTexObj @ 0x800299B4`
- GXInitTexObj　`GXInitTexObj @ 0x80029A44`
- GXInitTexObj　`GXInitTexObj @ 0x800EFCE4`
- GXInitTexObj　`GXInitTexObj @ 0x800EFD94`
- GXInitTexObj　`GXInitTexObj @ 0x800EFE44`
- GXInitTexObj　`GXInitTexObj @ 0x80110F9C`
- GXInitTexObj　`GXInitTexObj @ 0x8013C640`
- GXBegin　`GXBegin @ 0x8013C8B0`
- GXBegin　`GXBegin @ 0x8013CB50`
- GXInitTexObj　`GXInitTexObj @ 0x80169718`
- GXInitTexObj　`GXInitTexObj @ 0x80169798`
- GXInitTexObj　`GXInitTexObj @ 0x8017F018`
- GXBegin　`GXBegin @ 0x801FE42C`
- GXInitTexObj　`GXInitTexObj @ 0x802431D0`
- GXBegin　`GXBegin @ 0x80246960`
- GXBegin　`GXBegin @ 0x80246D94`
- GXInitTexObj　`GXInitTexObj @ 0x8024B478`
- GXInitTexObj　`GXInitTexObj @ 0x80276228`
- GXInitTexObj　`GXInitTexObj @ 0x802EAB88`
- GXBegin　`GXBegin @ 0x802EB2C8`
- GXBegin　`GXBegin @ 0x802EB58C`
- GXInitTexObj　`GXInitTexObj @ 0x80320B14`
- GXInitTexObj　`GXInitTexObj @ 0x80320B5C`
- GXInitTexObj　`GXInitTexObj @ 0x80320BA4`
- GXBegin　`GXBegin @ 0x80321938`
- GXBegin　`GXBegin @ 0x8032AAD8`
- GXInitTexObj　`GXInitTexObj @ 0x8032B420`
- GXInitTexObj　`GXInitTexObj @ 0x8032C684`
- GXInitTexObj　`GXInitTexObj @ 0x8032EE74`
- GXInitTexObj　`GXInitTexObj @ 0x8037F404`
- GXSetBlendMode　`GXSetBlendMode @ 0x8037F8B0`
- GXBegin　`GXBegin @ 0x8037FB28`
- GXSetNumTevStages　`GXSetNumTevStages @ 0x803801BC`
- GXSetTevColorOp　`GXSetTevColorOp @ 0x803802E0`
- GXSetTevAlphaOp　`GXSetTevAlphaOp @ 0x80380350`
- GXInitTexObj　`GXInitTexObj @ 0x8038E87C`
- GXInitTexObj　`GXInitTexObj @ 0x8038E9D8`
- GXInitTexObj　`GXInitTexObj @ 0x803D1D2C`
- GXBegin　`GXBegin @ 0x803D210C`
- GXInitTexObj　`GXInitTexObj @ 0x803EE388`
- GXInitTexObj　`GXInitTexObj @ 0x8045BC3C`
- GXInitTexObj　`GXInitTexObj @ 0x8045BE00`
- GXInitTexObj　`GXInitTexObj @ 0x804A6748`
- GXInitTexObj　`GXInitTexObj @ 0x804A6790`
- GXBegin　`GXBegin @ 0x804A6F64`
- GXBegin　`GXBegin @ 0x804A7150`
- GXInitTexObj　`GXInitTexObj @ 0x804C563C`
- GXInitTexObj　`GXInitTexObj @ 0x804C56AC`
- GXBegin　`GXBegin @ 0x804C6058`
- GXBegin　`GXBegin @ 0x804EABB4`
- GXInitTexObj　`GXInitTexObj @ 0x8050BA84`
- GXInitTexObj　`GXInitTexObj @ 0x8050BB34`
- GXInitTexObj　`GXInitTexObj @ 0x8050BBE4`
- GXInitTexObj　`GXInitTexObj @ 0x8050BC94`
- GXInitTexObj　`GXInitTexObj @ 0x80559EF4`
- GXBegin　`GXBegin @ 0x8055A9B8`
- GXInitTexObj　`GXInitTexObj @ 0x8055AF58`
- GXBegin　`GXBegin @ 0x80584038`
- GXInitTexObj　`GXInitTexObj @ 0x805A1C98`
- GXInitTexObj　`GXInitTexObj @ 0x805A1E7C`
- GXBegin　`GXBegin @ 0x806125F4`
- GXInitTexObj　`GXInitTexObj @ 0x8062A7C0`
- GXInitTexObj　`GXInitTexObj @ 0x80638C2C`
- GXBegin　`GXBegin @ 0x80639060`
- GXBegin　`GXBegin @ 0x80642084`
- GXInitTexObj　`GXInitTexObj @ 0x80689B6C`
- GXInitTexObj　`GXInitTexObj @ 0x8070DDE8`
- GXSetTexCoordGen2　`GXSetTexCoordGen2 @ 0x807112F0`
- GXSetNumTevStages　`GXSetNumTevStages @ 0x807115EC`
- GXSetTevSwapMode　`GXSetTevSwapMode @ 0x80711688`
- GXSetTevColorOp　`GXSetTevColorOp @ 0x807116CC`
- GXSetTevAlphaOp　`GXSetTevAlphaOp @ 0x80711720`
- GXSetNumTevStages　`GXSetNumTevStages @ 0x80711B7C`
- GXSetNumIndStages　`GXSetNumIndStages @ 0x80711C8C`
- GXSetBlendMode　`GXSetBlendMode @ 0x80711E00`
- GXInitTexObj　`GXInitTexObj @ 0x80718C5C`
- GXInitTexObj　`GXInitTexObj @ 0x8072364C`
- GXSetNumTevStages　`GXSetNumTevStages @ 0x8073AC80`
- GXSetTevColorOp　`GXSetTevColorOp @ 0x8073ACFC`
- GXSetTevAlphaOp　`GXSetTevAlphaOp @ 0x8073AD18`
- GXSetBlendMode　`GXSetBlendMode @ 0x8073AE94`
- GXInitTexObj　`GXInitTexObj @ 0x8073C228`
- GXSetTexCoordGen2　`GXSetTexCoordGen2 @ 0x8073C5A8`
- GXSetTexCoordGen2　`GXSetTexCoordGen2 @ 0x8073C604`
- GXBegin　`GXBegin @ 0x8073D1DC`
- GXBegin　`GXBegin @ 0x8073D3CC`
- GXBegin　`GXBegin @ 0x8073E3B4`
- GXBegin　`GXBegin @ 0x80743014`
- GXBegin　`GXBegin @ 0x80746E84`
- GXBegin　`GXBegin @ 0x8074734C`
- GXBegin　`GXBegin @ 0x807476AC`
- GXBegin　`GXBegin @ 0x80747AEC`
- GXInitTexObj　`GXInitTexObj @ 0x8074FB64`
- GXInitTexObj　`GXInitTexObj @ 0x8074FEE8`
- GXInitTexObj　`GXInitTexObj @ 0x80757F74`
- GXSetTexCoordGen2　`GXSetTexCoordGen2 @ 0x8077C4FC`
- GXSetNumTevStages　`GXSetNumTevStages @ 0x8077C7CC`
- GXSetTevSwapMode　`GXSetTevSwapMode @ 0x8077C86C`
- GXSetTevColorOp　`GXSetTevColorOp @ 0x8077C8B0`
- GXSetTevAlphaOp　`GXSetTevAlphaOp @ 0x8077C904`
- GXSetNumTevStages　`GXSetNumTevStages @ 0x8077CD5C`
- GXSetNumIndStages　`GXSetNumIndStages @ 0x8077CE6C`
- GXSetBlendMode　`GXSetBlendMode @ 0x8077CFEC`
- GXInitTexObj　`GXInitTexObj @ 0x8077D2C4`
- GXInitTexObj　`GXInitTexObj @ 0x807A6478`
