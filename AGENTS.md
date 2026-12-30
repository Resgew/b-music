# AGENTS.md
---

## 1. 硬性工程约束

1. **语言标准**：严格使用 **C++20**。
2. **代码格式化**：`src/core` 下的代码严格遵循 **LLVM Code Format**（`src/core/.clang-format`，`ColumnLimit: 80`、`SortIncludes: true`、`FixNamespaceComments: false`），与 UI 代码的格式不同。
   - Win32 平台包含系统头文件时，`#include <windows.h>` 与 `<bcrypt.h>` / `<wincrypt.h>` 之间**必须空一行**，防止 `SortIncludes: true` 按字母序将 `<bcrypt.h>` 或 `<wincrypt.h>` 排到 `<windows.h>` 之前导致编译失败。
3. **零注释原则**：`src/core` 下所有源码文件（`.hpp`、`.cpp`）**严禁出现任何注释**（禁止 `//`、`/* */`）。
4. **错误处理与 JSON 约束**：
   - 内部与公开接口统一使用 `Result<T>`（配合 `BMN_TRY` / `BMN_TRY_ASSIGN`），不向调用方抛异常。
   - `nlohmann_json` 已关闭隐式类型转换（`JSON_ImplicitConversions=OFF`），读取字段一律通过 `src/core/client/json_helpers.hpp` 中的 `j_str`、`j_int`、`j_i64`、`j_double`、`j_bool`、`j_str_array` 或显式 `.get<T>()`。
5. **安全与无损联调约束**：
   - 严禁在终端输出、日志、断言或仓库文件中打印或硬编码真实用户的敏感凭证（如 `MUSIC_U`、`MUSIC_R_U`、`__csrf` 明文）。
   - 在线联调必须保持**幂等与零残留**：创建的临时隐私歌单、一起听房间、红心/收藏状态变更必须在联调结束时立即清理或回滚；严禁在导入本机真实客户端 Session 时调用 `logout()`（否则会使正在运行的桌面客户端服务端 Token 失效）。

---

## 2. 架构与目录分层

```mermaid
flowchart TD
    Caller["服务层 (src/app/music/MusicApi)"] --> Client["CloudMusicClient (src/core/client/*)"]
    Client --> Http["HttpClient (src/core/network/http_client.cpp)"]
    Client --> Lyric["Lyric Parser (src/core/lyric/lyric_parser.cpp)"]
    Client --> Unblock["Unblock Providers (src/core/unblock/unblock_provider.cpp)"]
    Client --> Fav["FavoriteSongsManager (src/core/favorite/favorite_manager.cpp)"]
    Client --> Afp["Audio Fingerprint (src/core/audio/fingerprint.cpp)"]
    Afp --> Crypto
    Http --> Cookie["CookieJar & Session Importer (src/core/cookie/*)"]
    Http --> Crypto["Crypto Engine: WEAPI / EAPI / XEAPI / Watchman (src/core/crypto/*)"]
    Unblock --> Http
    Unblock --> Crypto
    Cookie --> Crypto
```

| 模块路径 | 职责说明 |
| :--- | :--- |
| `src/core/core.hpp` | 汇总头文件 |
| `src/core/base/error.hpp` | `Errc` 错误码、`Error`、`Result<T>`、`BMN_TRY` / `BMN_TRY_ASSIGN` |
| `src/core/base/types.hpp` | 全量强类型请求/响应结构体与枚举定义 |
| `src/core/crypto/hash.cpp` | 自研零外部依赖 `MD5`、`SHA-256`、`HMAC-SHA256`、`HKDF-SHA256` |
| `src/core/crypto/aes.cpp` | `AES-128/256` 的 `ECB`、`CBC`（PKCS#7）、`GCM`（AEAD）实现 |
| `src/core/crypto/x25519.cpp` | `X25519` 椭圆曲线密钥交换与系统 CSPRNG（Windows `BCryptGenRandom`） |
| `src/core/crypto/kuwo_des.cpp` | 酷我音源解封所需的自定义 `DES` + Base64 编码实现 |
| `src/core/crypto/encoding.cpp` | 标准/URL-Safe Base64、Hex、URL 编解码、`zlib-ng` Gzip/Zlib 压缩与 Gzip 解压 |
| `src/core/audio/fingerprint.cpp` | 听歌识曲音频指纹：8 kHz 单声道 PCM 经 Hamming 窗 + KISS FFT 对数谱峰值提取，序列化后 Zlib 压缩 + AES-128-ECB 加密 + Base64，与网易云 `afp.wasm` 输出逐字节一致 |
| `src/core/audio/effects.cpp` | 网易云音效：解析 `.ncae` 文件（参数 JSON 或脉冲响应 WAV），按压缩、均衡、卷积、立体声增强、混响、延迟、旋转、限幅的顺序处理双声道音频；没有 `aev2` 外层的文件只读 `eq`、`bt`、`se`、`rvb`、`rotate`，与原版一致。仓库不放任何音效文件，运行时按当前账号的权益下载 |
| `src/core/audio/head_response.hpp` | 旋转音效用的头部响应数据，来自 MIT KEMAR 公开测量，由脚本生成，不要手改 |
| `src/core/audio/master_effect.cpp` | AI调音大师：把歌曲自己的音效参数、“通透”底子和用户偏好合成一份参数，照网易云 `compose-effect.js` 重写。底子和偏好参数由 `get_master_sound_material` 从官方地址下载，不要写进代码 |
| `src/core/audio/emotion_effect.cpp` | 情绪调音师：按歌曲标签或音频特征判断情绪，再按曲风选模板。模板由 `src/app/player/EmotionPresets.cpp` 从本机网易云客户端的 `package/orpheus.ntpk` 读取（`extract_emotion_presets` 解析其中的 JS），不要写进仓库；没装客户端时横幅隐藏 |
| `src/core/audio/automix.cpp` | 智能过渡（AutoMix）过渡方案计算：照网易云混合页 JS（webpack 模块 1366 `automixEffect`，非 App 内分支）逐项重写，按曲风、节奏、人声、氛围、伴奏、静音依次选策略，输出两首歌的音量曲线、高低通截止频率曲线、A 的变速曲线和 B 的起播点；非 MSVC 编译需 `-ffp-contract=off` 才与原版逐项一致 |
| `src/core/crypto/ncm_crypto.cpp` | 网易云三大协议（`WEAPI`、`EAPI`、`XEAPI`）、公钥验签、`Watchman` 反作弊令牌、匿名登录 `deviceId` 编码 |
| `src/core/cookie/cookie_jar.cpp` | 线程安全多路径 `CookieJar`（支持同 Cookie 名不同 `Path` 精确路由）及 `.yklcook` 加密持久化 |
| `src/core/cookie/session_importer.cpp` | 零 SQLite 依赖直接读取运行中网易云桌面端 `Cookies`（SQLite3 B-Tree + `-wal` 日志帧合并 + DPAPI `LocalPrefs.json` + AES-256-GCM `v10`/`v20` 解密） |
| `src/core/network/websocket.cpp` | 基于 libcurl `CONNECT_ONLY` 自建的最小 WebSocket 客户端（握手、掩码帧、分片、ping/pong），因为内置 curl 关闭了 WebSocket 支持 |
| `src/core/network/http_client.cpp` | 基于 `libcurl`（Windows 原生 Schannel TLS）的 HTTP 客户端，自动封装 `WEAPI`/`EAPI`/`XEAPI` 请求头、维护 `XEAPI` 动态会话（`x-encr-ssid` / `x-encr-sskey`）并自动解密 `e_r` 响应；请求失败时按 `XEAPI`、`EAPI`、`WEAPI` 依次重试，但 `is_write_api` 列出的写接口只在确认服务端没有该接口时才重发，新增写接口要加进这个列表 |
| `src/core/network/device_info.cpp` | 按本机生成客户端格式的 `deviceId`、`clientSign`、`osver`；网卡只取物理网卡，跳过虚拟网卡。首次生成的标识由 `MusicApi` 加密存到 `Device`，之后启动用 `set_local_device_identity` 沿用 |
| `src/core/network/ca_bundle.cpp` | Linux 版 libcurl 用 mbedTLS 且编译时不带证书，运行时按 `CURL_CA_BUNDLE`、`SSL_CERT_FILE` 和常见发行版路径找系统 CA 证书文件（只找一次）；所有 `curl_easy_init` 之后都要调用 `apply_system_ca`，Windows（Schannel）和 macOS（系统 curl）上不做处理 |
| `src/core/im/nim_chatroom.cpp` | 网易云信 Web 聊天室客户端（LBS 取地址、socket.io 0.9、IM 登录 2_3、聊天室登录 13_2、心跳、消息 ACK、断线重连），一起听房间消息走这里；appKey 取自 `cloudmusic.dll`，凭证来自 `/api/middle/im/token/get` |
| `src/core/lyric/lyric_parser.cpp` | 原文 LRC + 翻译 + 罗马音 + YRC 逐字歌词融合解析、Levenshtein 对齐、间奏插入、CJK/拖长音标记与时间二分查找 |
| `src/core/unblock/unblock_provider.cpp` | 无版权/灰歌三方音源回退（按酷我、GDStudio、Toubiec 的顺序；酷我先试 DES `convert_url2`，再试 `convert_url3`，约 64 kbps；`Toubiec` 实测已失效），播放器在官方链接为空或只有试听片段时调用 |
| `src/core/unblock/gdstudio.cpp` | GDStudio 三个节点轮流请求，前两个节点要带签名（`crypto::gdstudio_signature`，改过常量的 MD5，含对方版本号）；实测对无版权歌拿不到链接，对有版权的会员歌能拿到网易云 CDN 链接 |
| `src/core/client/ncm_client.cpp` | `CloudMusicClient` 核心：登录/扫码/Session 导入导出、歌曲详情/音质/副歌/百科（`creatives` 拆成标题和取值条目）/红心数/音频特征（AutoMix 素材 `/api/song/feature/detail`）/播放下载链接、推荐/私人 FM/榜单、歌词、基础搜索、签到、心动模式 |
| `src/core/client/ncm_client_catalog.cpp` | 歌单 CRUD 与广场分类、歌手详情/歌曲/专辑/MV/收藏、专辑详情/新碟/收藏、多类型 `cloudsearch`、新版评论 v2 与楼层回复（每条评论解析自己的 `threadId`，置顶活动评论的线程不是当前歌曲）、删除评论（楼层回复带 `threadId`） |
| `src/core/client/ncm_client_features.cpp` | 音乐云盘（查询/匹配/删除/NOS 上传）、播客电台与声音、推荐声音（`recommendVoiceVOS` 解析为节目）、MV/Mlog 视频流、用户资料查询/编辑/头像上传/听歌排行、播客首页/分类/订阅、一起听（建房、接受邀请、房间检查、心跳、播放指令与歌单同步上报、拉取、互关好友、邀请、结束）与云信 IM 凭证、听歌识曲、音效列表、权益查询、使用登记、文件下载和智能音效按歌取风格，消息中心（私信及卡片内容解析/历史/卡片发送，专辑卡片走 `/api/msg/private/send` 的 `type=album`；收到评论和 `@我` 带被评论资源；通知按类型解析发起人和对象；未读数） |

UI 不直接调用 `CloudMusicClient`，经由服务层 `MusicApi::request` 在后台线程执行，结果回到主线程。

---

## 3. 逆向工程材料与协议参考

### 3.1 本机网易云客户端（Windows 3.1.x）关键逆向位置

本机客户端程序与数据分布在以下两个目录：

1. **安装目录**：`C:\Program Files (x86)\NetEase\CloudMusic\`
   - `cloudmusic.dll`：客户端核心原生模块（内部代号 `orpheus`）。包含：
     - `XEAPI`（内部亦称 `AEAPI` / `Aegis`）加解密逻辑、静态密钥与请求头构造（`X-Client-Enc-State: ENCRYPTED`、`x-aeapi: true`）。
     - 原生业务接口路径字符串（例如 `/api/listen/together/yunxin/token/get` 等 C++ 层直接发起的请求）。可用正则 `/api/[a-zA-Z0-9_/\-]+` 扫描二进制提取。
     - 匿名设备名编码密钥 `"3go8&$8*3*3h0k(2)2"`。
2. **用户数据目录**：`%LOCALAPPDATA%\NetEase\CloudMusic\`
   - `info`：纯文本文件，内容为当前已登录账号的 `userId`。
   - `Aegis\pubkey`：JSON 文件，保存当前客户端协商缓存的 `XEAPI` 服务端 X25519 公钥：
     `{"publicKey":"<base64_32bytes>","version":"3000000010000","sk":"...","nextUpdateTime":...}`。
   - `webapp91x64\LocalPrefs.json`（注意 CEF 91 存于此文件而非 `Local State`）：
     `os_crypt.encrypted_key` 字段 Base64 解码后前 5 字节为 `"DPAPI"`，剥离前缀后调用 Windows `CryptUnprotectData` 即可得到 32 字节 AES-256-GCM 主密钥。
   - `webapp91x64\Cookies`（及运行时的 `Cookies-wal`）：
     Chromium SQLite3 数据库，`cookies` 表 `encrypted_value` 格式为 `"v10"`（3B）+ `IV`（12B）+ `Ciphertext` + `Tag`（16B），AAD 为空。包含 `MUSIC_U`（主登录态）、`MUSIC_R_U`（刷新令牌，绑定 `/api/login/token/refresh` 与 `/eapi/login/token/refresh`）、`__csrf`、`deviceId`、`clientSign`、`appver`、`osver`。客户端运行时文件处于写锁状态，必须以 `FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE` 打开读取。
   - `WebPackage\`：客户端热更新前端包缓存目录，包含混合页面调用的 `/api/...` 路由与参数名定义（扫描时请跳过 `Cache\` 音频缓存目录以避免扫描 GB 级媒体分片）。

---

### 3.2 三大加密通道与网关映射

`CloudMusicClient::make_endpoint_options(api_path, json_data, preferred_mode, need_anti_cheat)` 负责将逻辑 API 路径（统一以 `/api/...` 开头）映射到实际网关：

| 模式 | URL 模板 | 请求体与关键 Header | 适用场景 |
| :--- | :--- | :--- | :--- |
| **`Weapi`** | `https://music.163.com/weapi/<subpath>` | `params=<double_aes_cbc_b64>&encSecKey=<rsa_hex>`，`Referer: https://music.163.com`，浏览器 UA | 网页端经典接口（如私信、通知、个人资料修改、部分歌单广场接口） |
| **`Eapi`** | `https://interface.music.163.com/eapi/<subpath>` | `params=<aes_ecb_upper_hex>`，自动注入 JSON `header`、`e_r`、`https:"true"`，`Origin: orpheus://orpheus` | 桌面端 2.x / 3.x 通用接口（支持 `e_r=true` 加密响应） |
| **`Xeapi`** | `https://interface.music.163.com/xeapi/<subpath>` | `b=<body_cipher>&s=<x25519_gcm_seal>&r=<session_info>`，Header 含 `X-Client-Enc-State: ENCRYPTED`、`x-aeapi: true`、`x-os: pc`、`x-appver` | 桌面端 3.1.x 最新加密通道（自动通过响应头 `x-encr-ssid` / `x-encr-sskey` 轮换 16 字节会话密钥） |
| **`Plain`** | `https://music.163.com/api/<subpath>` | 明文表单/JSON | 调试或极少数明文接口 |

**注意两类特殊细节**：
1. **`preferred_mode` 机制**：在 `make_endpoint_options` 中，当客户端默认模式为 `EncryptionMode::Eapi` 时，若某个旧接口仅在 `WEAPI` 网关稳定支持（如 `/api/msg/private/*`、`/api/forwards/get`、`/api/user/profile/update`），传入 `preferred_mode = EncryptionMode::Weapi` 会优先走 `WEAPI`；若接口同时支持 `EAPI`/`XEAPI`（如 `/api/song/lyric/v1`、`/api/v3/song/detail`、`/api/v1/cloud/get`），应传入 `default_crypto_`。
2. **反作弊令牌（`need_anti_cheat = true`）**：登录、短信、红心、批量 `/api/batch`、心动模式等敏感写接口需要传入 `need_anti_cheat = true`，`HttpClient` 会自动通过 `crypto::watchman_generate_token()` 生成 `X-antiCheatToken` 请求头与 `checkToken` 字段。

---

## 4. 后续扩展新 API 的标准步骤

### 第 1 步：使用已有客户端 Session 探测原始响应

先不写解析代码，用 `import_local_client_session()` 导入本机客户端 Session，再通过 `CloudMusicClient::request_raw` 验证新接口的路径、加密模式与返回 JSON 结构：

```cpp
b_music_base_ncm::CloudMusicClient client;
BMN_TRY(client.import_local_client_session());

b_music_base_ncm::ApiRequestOptions opts;
opts.url = "https://interface.music.163.com/xeapi/your/new/endpoint";
opts.api_path = "/api/your/new/endpoint";
opts.json_data = R"({"limit":10})";
opts.crypto = b_music_base_ncm::EncryptionMode::Xeapi;
BMN_TRY_ASSIGN(const auto resp, client.request_raw(opts));
```

### 第 2 步：定义强类型数据结构

在 `src/core/base/types.hpp` 中新增返回结构体（字段给齐默认初始值，不写任何注释）；若涉及跨文件复用的子对象解析，在 `src/core/client/json_helpers.hpp` 中添加 `inline` 解析辅助函数，一律使用 `j_str`、`j_int`、`j_i64`、`j_bool` 等安全读取器以兼容服务端 `null` 或数字/字符串混用字段。

### 第 3 步：声明并实现 `CloudMusicClient` 方法

1. 在 `src/core/client/client.hpp` 中声明新方法，返回 `Result<YourResultType>`。
2. 按功能归属放入对应源文件实现：
   - 登录、核心歌曲、歌词、推荐、搜索基础接口 -> `src/core/client/ncm_client.cpp`
   - 歌单、歌手、专辑、多类型搜索、评论 -> `src/core/client/ncm_client_catalog.cpp`
   - 云盘、电台播客、MV/Mlog、用户资料、一起听、消息中心等扩展特性 -> `src/core/client/ncm_client_features.cpp`
3. 标准实现模板（无注释）：

```cpp
Result<YourResultType> CloudMusicClient::get_your_feature(std::int64_t id) {
  nlohmann::json data;
  data["id"] = id;

  const auto opts = make_endpoint_options("/api/your/new/endpoint", data.dump(),
                                          default_crypto_, false);
  BMN_TRY_ASSIGN(const auto resp, http_.api_request(opts));
  BMN_TRY_ASSIGN(const auto doc,
                 parse_response_json(resp, "get_your_feature"));

  YourResultType out{};
  out.code = j_int(doc, "code", -1);
  return out;
}
```

### 第 4 步：格式化、零注释检查与编译

在 PowerShell 中于仓库根目录执行：

```powershell
Get-ChildItem -Path src/core -Recurse -Include *.hpp,*.cpp | ForEach-Object {
  clang-format -i $_.FullName
  clang-format --dry-run --Werror $_.FullName
}

cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```
