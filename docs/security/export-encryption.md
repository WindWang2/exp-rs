# 导出加密（sicnu.export-vault/1）

口令保护的导出包：把一个导出目录打包成单个自认证容器，交付（邮件/网盘）后凭口令还原并接回既有校验链。实现位于 `src/processing/framework/output_crypto.{h,cpp}`（容器核心，Qt-free）与 `src/processing/framework/export_archive.{h,cpp}`（编排层）；CLI 面为 `outputs pack` / `outputs unpack`（`src/cli/outputs_crypto_commands.cpp`，ADR 0211 退出码）；Dock 入口为「窗口 → 加密导出包…」（`ExportCryptoDialog`）。

## 容器格式（version 1）

```
preamble (12B): "SICNUVLT"(8) | u16le version=1 | u16le flags=0
u32le headerJsonLen (偏移 12..15)
header JSON (UTF-8, 明文):
  schema "sicnu.export-vault/1", version 1,
  kdf { name "PBKDF2-HMAC-SHA256", iterations 600000, salt b64(16B) },
  cipher { backend "openssl-enc-aes-256-ctr" },
  files [ { name(相对路径, 正斜杠), size, sha256(64hex 明文摘要), nonce b64(16B), offset, bytes } … ]
headerMac (32B) = HMAC-SHA256(macKey, "SICNU vault hdr" ‖ headerJsonBytes)
每文件: 密文(bytes=size, CTR 无填充) ‖ fileMac(32B)
fileMac = HMAC-SHA256(macKey, "SICNU vault fil" ‖ le64(i) ‖ le64(nameLen) ‖ name ‖ le64(size) ‖ sha256hex ‖ nonce ‖ 密文)
```

设计要点：

- **明文头承载文件名 / 大小 / sha256**——不解密即可核对清单与结构（头本身由 headerMac 以密钥认证；无口令时只能读，不能改）。
- **Encrypt-then-MAC**：认证在解密之前完成。口令错误或任一字节被篡改 → `AUTH_FAILED`，**任何明文都不会落盘**。
- 每文件独立随机 nonce 作 AES-256-CTR 的 IV（NIST SP 800-38A 唯一性要求）。
- 单文件上限 8 GiB；全部哈希 / MAC / 复制按 64 KiB 分块流式处理，内存占用与文件大小无关。
- 文件名拒绝绝对路径、`..`、反斜杠（解包防路径穿越）；symlink 不跟随、不打包。

## 密码学构造（全部为公开标准，无自创原语）

| 用途 | 算法 | 出处 |
| --- | --- | --- |
| 口令派生（64B 主密钥） | PBKDF2-HMAC-SHA256，默认 600,000 轮 | RFC 8018；轮数遵循 OWASP 2023 建议 |
| 密钥分离 | master = encKey(32) ‖ macKey(32) | TLS 1.2 key_block 同形 |
| 认证 | HMAC-SHA256（域分隔前缀 hdr/fil） | RFC 2104 / FIPS 198 |
| 机密性 | AES-256-CTR（每文件随机 IV） | NIST SP 800-38A |
| 组合 | Encrypt-then-MAC | Bellare–Namprempre 组合安全性 |

**为什么默认后端调用系统工具**：Qt（含 6.12）提供 PBKDF2/HMAC/SHA-256 但**没有任何分组密码**；进程内 AES 需要引入 OpenSSL/libsodium 之类的审计密码库作为构建依赖（当前构建闭包没有）。因此容器格式与后端解耦（`OutputCryptoBackend` 接缝）：默认后端 `openssl-enc-aes-256-ctr` 调用系统 `openssl enc` 工具（POSIX/Windows 均为常见系统组件）；工具缺失时所有入口**类型化拒绝**（`BACKEND_UNAVAILABLE`，CLI 退出码 5），绝不回退到自制密码。未来若人工决定在进程内链接审计密码库，只需替换后端实现，容器格式与已发布的包不受影响。

**派生密钥如何交给 openssl**：环境变量 `SICNU_EXPORT_VAULT_KEK` 传 hex 编码的 encKey（仅同用户可读）；nonce 以显式 `-iv` 传递（IV 非机密，头部本来就存）。密钥**永不出现在 argv、日志或磁盘**；`-nosalt -pbkdf2 -iter 1 -md sha256` 使 openssl 端的密钥/IV 确定可复现。openssl 对 CTR 错误口令会静默产废料——这正是外层 HMAC 存在的原因。

## 口令处理纪律

- 口令**不落盘、不进 argv、不进日志**；CLI 从 `SICNU_EXPORT_VAULT_PASSWORD` 或回显关闭的终端提示读取；对话框不持久化（关闭即清空）。
- 派生密钥（master/encKey/macKey）在 `SecureBytes` 中保存，用毕以 volatile 写零清空（best-effort；调用方持有的 QString/QStringList 拷贝无法清零，属已记录的残差限制）。
- 错误口令与篡改统一报 `AUTH_FAILED`（HMAC 常数时间比较），错误信息不区分两种情形。

## CLI 退出码（ADR 0211 稳定契约）

| 情形 | code |
| --- | --- |
| 成功 | 0 |
| 用法/缺参/未知子命令/源缺失/容器结构性无效 | 6 INVALID_INPUT |
| 口令错误 / 篡改 / 解包 IO 失败 | 3 EXECUTION_FAILURE |
| 后端（openssl）不可用 | 5 MISSING_DEPENDENCY |
| 解包成功但还原的 manifest 校验链失败 | 2 VALIDATION_FAILURE |

## 与导出链的关系

`asset:export`（`output_export`，未改动）产出目录 + `sicnu.output-manifest/1` manifest；`outputs pack` 把**已导出的目录**打包。解包后若还原树含 `manifest.json`，自动重跑 `verifyExportedTree`（size+sha256 逐条）——密文层认证之后是既有 manifest 校验链，两级独立：密文链失败 → exit 3；manifest 链失败 → exit 2（说明打包时源已不一致）。

## 后端可用性与决策所需事实

**本机诊断**：`outputs pack --check-backend`（退出码：可用 0 / 不可用 5）在 stdout 输出一份 `sicnu.crypto-backend-status/1` JSON——后端名、是否可用、缺失项（缺什么）、工具版本行（探测到时）与三条可执行的下一步（安装系统 openssl 工具 / 改用不加密的 `outputs export` / 查阅本节的选型事实）。探测不读取任何用户数据（不开 vault、不碰导出目录、不打印环境变量的值或用户路径）。打包因后端失败时，错误提示（ADR 0211 四元组的 hint 段）包含同样的探测结果与三条下一步。

**选型决策所需事实**（供维护者裁决「是否引入进程内审计密码库」——#2873 D-1 人工决策项；本 track 不做决策）。事实只取自各项目官方文档（取到页面的日期 2026-12-28；取不到的字段如实标注 `not-verified`，不凭记忆填写）：

| 候选 | 许可证 | 许可证来源 | 平台覆盖 | 平台来源 | 包体增量 | 与 Qt 6.8 的关系 |
| --- | --- | --- | --- | --- | --- | --- |
| OpenSSL 3.x libcrypto（进程内链接） | Apache-2.0（"For the 3.0 release, and later releases derived from that, the Apache License v2 applies."） | [openssl-library.org/source/license](https://openssl-library.org/source/license) | `not-verified`（官方无平台矩阵单页；vcpkg port 存在性与系统工具普遍性为旁证） | — | `not-verified`（需真实构建测量） | Qt 6.8 官方文档确认 Qt 自带密码原语仅有 PBKDF1/2（QPasswordDigestor）、HMAC 与哈希——**没有分组密码**（[QPasswordDigestor](https://doc.qt.io/qt-6.8/qpassworddigestor.html)）；进程内 AES 必须来自第三方库。本项目构建闭包目前不含 OpenSSL |
| OpenSSL via vcpkg（同一候选的获取途径） | 同上（Apache-2.0，3.0+） | 同上 | port 存在，版本谱系 1.0.2o–3.6.x（页头 3.5.10） | [vcpkg.io/en/package/openssl](https://vcpkg.io/en/package/openssl) | `not-verified` | 同上 |
| libsodium | ISC（Frank Denis） | [github.com/jedisct1/libsodium LICENSE](https://github.com/jedisct1/libsodium/blob/master/LICENSE) | Windows（MinGW / MSVC 2017–2026 / vcpkg）、Linux/Unix、Android（AAR）、Apple 全系（xcframework）、WebAssembly | [libsodium.gitbook.io/doc/installation](https://libsodium.gitbook.io/doc/installation) | `not-verified`（需真实构建测量） | `not-verified`（独立 C 库；与 Qt 6.8 的链接共存无官方声明，需构建验证） |
| 维持现状（系统 `openssl` 工具后端） | 不引入依赖（工具按系统发行版许可分发）— `not-verified`（随发行版，无单一官方来源） | — | 依赖用户主机 PATH — 仓库现状（见本文档其余部分） | 本文档 | 0（无包体变化）— 仓库现状 | 无新链接（现状）— 仓库现状 |

补充事实（本地实现，ADR 0217）：容器格式 `sicnu.export-vault/1` 与后端解耦——`OutputCryptoBackend` 接缝之下替换实现时，容器格式与已发布的包都不变；密钥交付已按"不进 argv / 不落盘 / 不进父进程环境"实现（POSIX pipe fd / Windows 私有环境块）。决策时无需为此改动格式，只需提供同名接缝的新实现。

## 残差与威胁模型边界（如实声明）

- **同用户进程边界内不设防**：派生密钥经环境变量交给 openssl 子进程（`SICNU_EXPORT_VAULT_KEK`），argv/env 对**同 uid 进程**可读；攻击者若已获得同 uid 执行能力，本就足以读取进程内存与终端回显缓冲，此边界外的防护（跨用户隔离、审计密码库）属人工决策项（ADR 0217 / D-1）。openssl 经调用方 PATH 探测与调用（两次 exec）——PATH 含攻击者目录时假 openssl 可获 KEK，同属同 uid 边界内，记录备查。`--check-backend` 的诊断（version 行 / hint 开头的探测结果）在假 openssl 下同样可被该 PATH 条目撰写（内容截断到单行、仅作诊断展示，不参与任何解析或密钥路径）——对诊断文本的信任不应超过对本机 PATH 的信任。
- **crash 残留**：解包把明文先落在目标目录内不可预测名（`.sicnu-vault-<hex>-part-N.plain`）的暂存文件再 rename 落位；进程被 SIGKILL 时暂存文件可能残留（成败路径都会清理；kill -9 无法拦截）。暂存名不可预测且目录为解包时新建，预置 symlink 攻击不可行；对残留敏感的用户应自行检查目标目录。打包的 vault 先写 `<vault>.<hex>.building` 再原子 rename，崩溃不会在正式路径留下半个 vault。
- **verify→unpack 的设计取舍**：unpack 提取阶段不重验每文件 MAC，绑定由解密后对**头内 sha256 的复检**（double integrity）承担——头 sha256 已被 headerMac 认证，与密文层 MAC 等效绑定明文；此 TOCTOU 兜底理由即为本段，实现见 `output_crypto.cpp` 的解包循环。
- **QString 残留**：口令在 Qt 层的 `QString` 拷贝（对话框字段、CLI 交互行）无法保证清零（`SecureBytes` 覆盖派生密钥与显式 wipe 的字符串）；`toStdString()` 的临时 UTF-8 副本同属此类，已在实现头注释与本节声明。
