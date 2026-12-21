# RK5E01 函数映射

[RK5E01-functions.txt](RK5E01-functions.txt) 收录《Kirby’s Epic Yarn》美版 RK5E01 Rev 0 的 32,697 个函数入口和符号名。WiiCompiled 和 `gx_audit` 共用这份映射。文件只包含地址和名称，不含游戏代码或资源。

## 来源与许可

符号来自 [Swiftshine/key](https://github.com/Swiftshine/key) 项目及其贡献者，按 [CC0-1.0](CC0-1.0.txt) 提供。上游版本固定为 `dd51bc4501a3ac34a2cb3ab34eeccf2c509f2072`。

- [symbols.txt](https://github.com/Swiftshine/key/blob/dd51bc4501a3ac34a2cb3ab34eeccf2c509f2072/config/RK5E01/symbols.txt) 提供名称、地址和符号类型。
- [splits.txt](https://github.com/Swiftshine/key/blob/dd51bc4501a3ac34a2cb3ab34eeccf2c509f2072/config/RK5E01/splits.txt) 将 `.init` 和 `.text` 标为代码段。
- [config.yml](https://github.com/Swiftshine/key/blob/dd51bc4501a3ac34a2cb3ab34eeccf2c509f2072/config/RK5E01/config.yml) 指定对应 `main.dol` 的 SHA-1 为 `f4280a2b0709bfde4132be22e9f7fa8ecfa2a130`。

该版本的 `symbols.txt` 与旧工程固定的 [Swiftshine/key 7f2a9ab9](https://github.com/Swiftshine/key/blob/7f2a9ab9ad66d8e2f6eac52acc2c01dff0bd03a2/config/RK5E01/symbols.txt) 逐字节一致。上游[许可原文](https://github.com/Swiftshine/key/blob/dd51bc4501a3ac34a2cb3ab34eeccf2c509f2072/LICENSE)随映射保留。

## 转换与校验

从上述两个代码段选取 `type:function` 记录，保留原名（包括 `fn_` 占位名称），按地址升序排列。每行写入不带 `0x` 的 8 位大写十六进制地址、一个空格和符号名。文件使用 UTF-8、LF 换行，末行也有换行符。

```text
80004000 __check_pad3
80004030 __set_debug_bba
80004040 __get_debug_bba
80004050 __start
```

| 文件 | SHA-256 |
| --- | --- |
| 上游 `symbols.txt` | `eb9d7eb0ae076f7d11af446f2d8ac6e12c36fb3411388aa887dd9b8bf277d3f0` |
| `RK5E01-functions.txt` | `501451661f4bdfd9e6056c3efc02944d6ab44df3c3b5cd6e9b554a522d0fc757` |

更新映射时，同步核对上游版本、许可、条目数和[构建脚本](../tools/build/build.py)中的 `MAP_HASH`，再按[命令行构建测试](../docs/testing/README.md#命令行构建)验证。
