# RK5E01 · GX 覆盖报告

输入　`disc/DATA/files/env/Common/InGameCommon.gfa`

每行分别统计直接调用位置、资源记录和 FIFO 绘制或复制命令。同一记录内去重。静态命中不代表可达，FIFO 命中也不证明像素正确。已测试表示有对应的合成用例。

| 状态 | 功能 | DOL | 资源 | FIFO |
| --- | --- | ---: | ---: | ---: |
| 动态参数 | BRLYT 自动生成 TEV | 0 | 100 | 0 |
| 已实现待验证 | TEV 3 级 | 0 | 56 | 0 |
| 已实现待验证 | 纹理 RGB5A3 (5) | 0 | 1 | 0 |
| 已测试 | TEV 1 级 | 0 | 27 | 0 |
| 已测试 | TEV 2 级 | 0 | 34 | 0 |
| 已测试 | TEV 7 级 | 0 | 3 | 0 |
| 已测试 | TEV 加法 | 0 | 120 | 0 |
| 已测试 | TEV 纹理通道交换 | 0 | 3 | 0 |
| 已测试 | 加法混合 | 0 | 120 | 0 |
| 已测试 | 纹理 CMPR (14) | 0 | 27 | 0 |
| 已测试 | 纹理 I4 (0) | 0 | 33 | 0 |
| 已测试 | 顶点纹理坐标 | 0 | 150 | 0 |

## 输入统计

- BRLYT　6
- BRLYT 材质　220
- GFA　1
- TPL 图像　61
- U8　1

## 首次命中位置

- BRLYT 自动生成 TEV　`InGameCommon.gfa/InGameCommon.arc/GamePauseInfo.brlyt / BgColor`
- TEV 3 级　`InGameCommon.gfa/InGameCommon.arc/GamePauseInfo.brlyt / Window_00LT`
- 纹理 RGB5A3 (5)　`InGameCommon.gfa/InGameCommon.arc/PZ_ito2_C.tpl / TPL #0`
- TEV 1 级　`InGameCommon.gfa/InGameCommon.arc/BeadCallEffect.brlyt / BasePic_00`
- TEV 2 级　`InGameCommon.gfa/InGameCommon.arc/GamePauseInfo.brlyt / T00_PicIcon`
- TEV 7 级　`InGameCommon.gfa/InGameCommon.arc/GamePauseInfo.brlyt / T00_PicGray`
- TEV 加法　`InGameCommon.gfa/InGameCommon.arc/BeadCallEffect.brlyt / BasePic_00`
- TEV 纹理通道交换　`InGameCommon.gfa/InGameCommon.arc/GamePauseInfo.brlyt / T00_PicGray`
- 加法混合　`InGameCommon.gfa/InGameCommon.arc/BeadCallEffect.brlyt / BasePic_00`
- 纹理 CMPR (14)　`InGameCommon.gfa/InGameCommon.arc/IGI_tirorian_C.tpl / TPL #0`
- 纹理 I4 (0)　`InGameCommon.gfa/InGameCommon.arc/IGI_tirorian_A.tpl / TPL #0`
- 顶点纹理坐标　`InGameCommon.gfa/InGameCommon.arc/BeadCallEffect.brlyt / BasePic_00`
