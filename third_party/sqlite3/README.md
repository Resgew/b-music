# SQLite3 Amalgamation

本目录包含未经修改的 SQLite3 amalgamation 源码，供 `b-music` 的本地音乐索引数据库（`local_library.db`）和网易云官方客户端数据库只读快照解析静态链接使用。

## 版本与来源

- **版本**：`3.55.0`（`SQLITE_VERSION_NUMBER = 3055000`）
- **发布时间（UTC）**：`2026-12-07T14:18:39.794Z`
- **Source ID**：`2026-12-07 14:18:39 c63252be05c68d554991a6c822b67595ea358916c16f2c27d1c611000e56a985`
- **SCM 分支 / 标签**：`trunk` / `release major-release version-3.55.0`
- **官方下载页**：https://www.sqlite.org/download.html
- **官方源码包**：https://www.sqlite.org/2026/sqlite-amalgamation-3550000.zip
- **许可证**：Public Domain（https://www.sqlite.org/copyright.html）

## 文件校验和（SHA-256）

| 文件 | SHA-256 |
| :--- | :--- |
| `sqlite3.c` | `C6C26448911BC17F36C40881C797D8E8816E83C60D511F7C05F5F8E2B16FB719` |
| `sqlite3.h` | `C2CD1323702CCD68855B7006FB2B698A6D728FCABD450F3767F3FFDCE5B1F52F` |

## 审计与升级说明

升级时请从官方站点下载对应版本 amalgamation，仅替换 `sqlite3.c` 与 `sqlite3.h`，并同步更新本文件中的版本号、`Source ID`、官方源码包 URL 及 SHA-256 校验和。
