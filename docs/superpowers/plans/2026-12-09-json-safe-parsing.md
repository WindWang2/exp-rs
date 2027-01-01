# 实现计划：安全 JSON 解析（`sicnu::jsonio`）与 P0/P1 清偿

> **For agentic workers:** 按 Task 顺序执行，每步先写失败测试再改实现。
> 每个 issue 的精确 `path:line` 以 issue 正文为准，并在当前分支上重新定位一次；
> 本计划没有逐条复核行号。关闭 issue、评论都是对外动作，执行前必须得到用户批准。

> 计划日期：2026-12-09 · 对应路线图：`docs/superpowers/specs/2026-12-09-land-then-harden-roadmap.md` Phase 1a
> 状态：DONE_WITH_CONCERNS。库的代码是完整的；14 个迁移点的行号没有在本计划里复核。
> 启动时机：#2262、#2263、#2264 落地之后（见路线图 §7 顺序约束）。

**Goal:** 用一个轻量库把 12-08 审查里根因相同的 JSON 缺陷一次清掉：
#2269–#2282、#2302（P0 两个：#2269、#2270），并交付系统性 issue #2315 要求的 `sicnu::jsonio`。

**Architecture:** 新的轻量静态库 `sicnu_jsonio`（只依赖 jsoncpp）提供三样东西：
有名字的解析失败枚举、不抛异常的类型取值、线程级 locale 钉。
仓库里已有的三份安全解析实现收敛到它：`src/verify_adapters/bounded_io.cpp:91-120` 的 `parseJsonBounded`、
`src/verify/verify_locale.h` 的 `ClassicNumericLocale`、`src/grader/grader_json.cpp:230-271` 的 `parseJsonStrict`。
各入口迁移时只做「换入口 + 把裸取值换成类型取值」，不改业务逻辑。

**Tech Stack:** C++20、jsoncpp 1.9.6（`Json::CharReaderBuilder`）、CMake、Catch2 v3。

## 根因（三条，已在代码和记忆里核实）

1. jsoncpp 默认不限制嵌套深度，深度约 900 时线程栈溢出（实测，jsoncpp 1.9.6）。
2. 设置 `stackLimit` 后，超深输入是**抛** `Json::Exception`，不是返回 false。只设上限不 catch，等于把段错误换成未捕获异常。
3. `asInt()` / `asString()` / `asBool()` 在类型不符或越界时抛 `Json::LogicError`。只查 `isMember()` 不查类型的代码会把异常漏到顶层。

规则：每个解析不可信文本的入口必须同时有 `stackLimit` 和 `catch (const Json::Exception &)`；每个取值必须走类型检查。
`sicnu::jsonio` 把这两条规则变成唯一的写法。

---

## Task 1：建库

**Step 1: 头文件 `src/jsonio/jsonio.h`**

```cpp
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include <json/json.h>

namespace sicnu::jsonio
{

/// Nesting cap for untrusted documents. jsoncpp's default is unbounded and
/// overflows the thread stack near depth 900; past the cap the reader throws.
inline constexpr int kDefaultDepthLimit = 64;

/// Every way an untrusted document can be refused. Each has a name so callers
/// map it to an error code instead of catching std::exception.
enum class ParseFailure
{
    None,         ///< parsed
    SyntaxError,  ///< malformed text, comments, empty input
    TooDeep,      ///< nesting past the depth limit
    TooLarge,     ///< file input past the byte cap (parseFileBounded only)
    Unreadable    ///< file missing or not a regular file (parseFileBounded only)
};

struct ParseResult
{
    ParseFailure failure = ParseFailure::None;
    std::string detail;  ///< jsoncpp's own message, for logs; never shown raw to users
    Json::Value root;    ///< valid only when failure == ParseFailure::None
};

/// Parses untrusted text. Never throws: too-deep input comes back as TooDeep.
ParseResult parseBounded( std::string_view text, int depthLimit = kDefaultDepthLimit );

/// Reads a file capped at capBytes, then parses it. Never throws.
ParseResult parseFileBounded( const std::string &path, std::uint64_t capBytes,
                              int depthLimit = kDefaultDepthLimit );

// Typed access. Every getter returns std::nullopt when the key is absent or
// the value has another type; nothing here calls a throwing asXxx().
// Integers must be written as integer literals: 3.0 is a double and is refused.
std::optional<std::string> getString( const Json::Value &parent, const char *key );
std::optional<std::int32_t> getInt32( const Json::Value &parent, const char *key );
std::optional<std::int64_t> getInt64( const Json::Value &parent, const char *key );
std::optional<double> getDouble( const Json::Value &parent, const char *key );
std::optional<bool> getBool( const Json::Value &parent, const char *key );

// Same, for elements of an array (index past the end is std::nullopt).
std::optional<std::string> getStringAt( const Json::Value &array, Json::ArrayIndex index );
std::optional<std::int32_t> getInt32At( const Json::Value &array, Json::ArrayIndex index );

}
```

**Step 2: locale 钉 `src/jsonio/locale_pin.h` 与 `src/jsonio/locale_pin.cpp`**

把 `src/verify/verify_locale.h` 和它的 `.cpp` **移动**到 `src/jsonio/`，命名空间从 `sicnu::verify`
改成 `sicnu::jsonio`，其余逐字不变。它是线程级（Windows `_configthreadlocale`，POSIX `newlocale`/`uselocale`）的
RAII，不碰全局 locale，所以在多线程的 JobEngine worker 上使用是安全的。
`src/verify/verify_locale.h` 改成一个别名，现有调用方不动：

```cpp
#pragma once
#include "jsonio/locale_pin.h"
namespace sicnu::verify
{
using ClassicNumericLocale = ::sicnu::jsonio::ClassicNumericLocale;
}
```

`src/faultlab/util/canonical_json.cpp:80` 还有第三份同名类，本计划不动它，记入延后项。

**Step 3: 实现 `src/jsonio/jsonio.cpp`**

```cpp
#include "jsonio/jsonio.h"
#include "jsonio/locale_pin.h"

#include <filesystem>
#include <fstream>
#include <memory>

namespace sicnu::jsonio
{
namespace
{

bool isIntegerLiteral( const Json::Value &value )
{
    // jsoncpp's isInt()/isInt64() accept doubles that happen to be integral.
    return !value.isDouble();
}

const Json::Value *member( const Json::Value &parent, const char *key )
{
    if ( !parent.isObject() || !parent.isMember( key ) )
        return nullptr;
    return &parent[key];
}

const Json::Value *element( const Json::Value &array, Json::ArrayIndex index )
{
    if ( !array.isArray() || index >= array.size() )
        return nullptr;
    return &array[index];
}

} // namespace

ParseResult parseBounded( std::string_view text, int depthLimit )
{
    ParseResult result;
    Json::CharReaderBuilder builder;
    builder["allowComments"] = false;
    builder["stackLimit"] = depthLimit;
    const std::unique_ptr<Json::CharReader> reader( builder.newCharReader() );
    // A comma-decimal host locale would stop numbers at the first '.'.
    const ClassicNumericLocale pin;
    Json::Value root;
    std::string parseError;
    try
    {
        if ( !reader->parse( text.data(), text.data() + text.size(), &root, &parseError ) )
        {
            result.failure = ParseFailure::SyntaxError;
            result.detail = "invalid JSON: " + parseError;
            return result;
        }
    }
    catch ( const Json::Exception &exception )
    {
        // jsoncpp reports a stackLimit violation by throwing out of parse().
        result.failure = ParseFailure::TooDeep;
        result.detail = std::string( "invalid JSON: " ) + exception.what();
        return result;
    }
    result.root = std::move( root );
    return result;
}

ParseResult parseFileBounded( const std::string &path, std::uint64_t capBytes, int depthLimit )
{
    ParseResult result;
    std::error_code ec;
    if ( !std::filesystem::is_regular_file( std::filesystem::u8path( path ), ec ) || ec )
    {
        result.failure = ParseFailure::Unreadable;
        result.detail = "not a regular file: " + path;
        return result;
    }
    const auto size = std::filesystem::file_size( std::filesystem::u8path( path ), ec );
    if ( ec )
    {
        result.failure = ParseFailure::Unreadable;
        result.detail = "cannot stat: " + path;
        return result;
    }
    if ( size > capBytes )
    {
        result.failure = ParseFailure::TooLarge;
        result.detail = "file exceeds the " + std::to_string( capBytes ) + " byte cap: " + path;
        return result;
    }
    std::ifstream file( std::filesystem::u8path( path ), std::ios::binary );
    if ( !file )
    {
        result.failure = ParseFailure::Unreadable;
        result.detail = "cannot open: " + path;
        return result;
    }
    std::string text( static_cast<std::size_t>( size ), '\0' );
    file.read( text.data(), static_cast<std::streamsize>( size ) );
    if ( file.bad() )
    {
        result.failure = ParseFailure::Unreadable;
        result.detail = "read error: " + path;
        return result;
    }
    text.resize( static_cast<std::size_t>( file.gcount() ) );
    return parseBounded( text, depthLimit );
}

std::optional<std::string> getString( const Json::Value &parent, const char *key )
{
    const Json::Value *v = member( parent, key );
    if ( !v || !v->isString() )
        return std::nullopt;
    return v->asString();
}

std::optional<std::int32_t> getInt32( const Json::Value &parent, const char *key )
{
    const Json::Value *v = member( parent, key );
    if ( !v || !isIntegerLiteral( *v ) || !v->isInt() )
        return std::nullopt;
    return static_cast<std::int32_t>( v->asInt() );
}

std::optional<std::int64_t> getInt64( const Json::Value &parent, const char *key )
{
    const Json::Value *v = member( parent, key );
    if ( !v || !isIntegerLiteral( *v ) || !v->isInt64() )
        return std::nullopt;
    return static_cast<std::int64_t>( v->asInt64() );
}

std::optional<double> getDouble( const Json::Value &parent, const char *key )
{
    const Json::Value *v = member( parent, key );
    if ( !v || !v->isNumeric() )
        return std::nullopt;
    return v->asDouble();
}

std::optional<bool> getBool( const Json::Value &parent, const char *key )
{
    const Json::Value *v = member( parent, key );
    if ( !v || !v->isBool() )
        return std::nullopt;
    return v->asBool();
}

std::optional<std::string> getStringAt( const Json::Value &array, Json::ArrayIndex index )
{
    const Json::Value *v = element( array, index );
    if ( !v || !v->isString() )
        return std::nullopt;
    return v->asString();
}

std::optional<std::int32_t> getInt32At( const Json::Value &array, Json::ArrayIndex index )
{
    const Json::Value *v = element( array, index );
    if ( !v || !isIntegerLiteral( *v ) || !v->isInt() )
        return std::nullopt;
    return static_cast<std::int32_t>( v->asInt() );
}

} // namespace sicnu::jsonio
```

**Step 4: 构建目标 `src/jsonio/CMakeLists.txt`**

```cmake
add_library( sicnu_jsonio STATIC
    jsonio.cpp
    locale_pin.cpp
)
target_include_directories( sicnu_jsonio PUBLIC ${CMAKE_SOURCE_DIR}/src )
target_link_libraries( sicnu_jsonio PUBLIC jsoncpp )
```

在 `src/CMakeLists.txt` 里注册，写法与现有的 `sicnu_platform` 目标一致
（用 `git grep -n 'sicnu_platform' -- src/CMakeLists.txt` 找到它所在的位置和写法，照做）。
`jsoncpp` 是根 `CMakeLists.txt:687-702` 归一化出来的目标名，直接用。
同时让 `sicnu_verifier` 链接 `sicnu_jsonio`（它现在通过别名使用 locale 钉）。

**Step 5: 测试 `tests/test_jsonio.cpp`**

```cpp
#include <catch2/catch_test_macros.hpp>
#include "jsonio/jsonio.h"

#include <cstdint>
#include <optional>
#include <string>

using namespace sicnu::jsonio;

TEST_CASE( "jsonio::parseBounded refuses instead of throwing on hostile input", "[jsonio]" )
{
    SECTION( "a valid document parses" )
    {
        const ParseResult ok = parseBounded( R"({"a":[1,2,{"b":"x"}]})" );
        REQUIRE( ok.failure == ParseFailure::None );
        REQUIRE( ok.root["a"][2]["b"].asString() == "x" );
    }
    SECTION( "malformed text is a syntax error" )
    {
        const ParseResult bad = parseBounded( "{\"a\":" );
        REQUIRE( bad.failure == ParseFailure::SyntaxError );
        REQUIRE_FALSE( bad.detail.empty() );
    }
    SECTION( "nesting past the depth limit is TooDeep, not a crash" )
    {
        const ParseResult deep = parseBounded( std::string( 500, '[' ) + std::string( 500, ']' ) );
        REQUIRE( deep.failure == ParseFailure::TooDeep );
    }
    SECTION( "the depth limit belongs to the caller" )
    {
        const std::string doc = "[[[[1]]]]";
        REQUIRE( parseBounded( doc, 2 ).failure == ParseFailure::TooDeep );
        REQUIRE( parseBounded( doc, 8 ).failure == ParseFailure::None );
    }
    SECTION( "comments are not JSON" )
    {
        REQUIRE( parseBounded( "{\"a\": 1} // trailing" ).failure == ParseFailure::SyntaxError );
    }
}

TEST_CASE( "jsonio::parseFileBounded names file failures", "[jsonio]" )
{
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const std::string path = ( tmp.path() + "/doc.json" ).toStdString();

    SECTION( "a missing file is Unreadable" )
    {
        REQUIRE( parseFileBounded( path, 1024 ).failure == ParseFailure::Unreadable );
    }
    SECTION( "a file past the cap is TooLarge" )
    {
        QFile file( QString::fromStdString( path ) );
        REQUIRE( file.open( QIODevice::WriteOnly ) );
        file.write( "{\"a\":\"0123456789\"}" );
        file.close();
        REQUIRE( parseFileBounded( path, 8 ).failure == ParseFailure::TooLarge );
        REQUIRE( parseFileBounded( path, 64 ).failure == ParseFailure::None );
    }
}

TEST_CASE( "jsonio typed getters return nullopt instead of throwing", "[jsonio]" )
{
    const ParseResult parsed = parseBounded(
        R"({"s":"text","i":7,"big":2147483648,"huge":18446744073709551616,"f":1.5,"fi":3.0,)"
        R"("b":true,"n":null,"arr":[{"id":"a"},42]})" );
    REQUIRE( parsed.failure == ParseFailure::None );
    const Json::Value &v = parsed.root;

    REQUIRE( getString( v, "s" ) == std::optional<std::string>( "text" ) );
    REQUIRE( getString( v, "i" ) == std::nullopt );
    REQUIRE( getString( v, "missing" ) == std::nullopt );

    REQUIRE( getInt32( v, "i" ) == std::optional<std::int32_t>( 7 ) );
    REQUIRE( getInt32( v, "big" ) == std::nullopt );  // asInt() throws Json::LogicError here
    REQUIRE( getInt32( v, "fi" ) == std::nullopt );   // 3.0 is a double literal
    REQUIRE( getInt64( v, "big" ) == std::optional<std::int64_t>( 2147483648LL ) );
    REQUIRE( getInt64( v, "huge" ) == std::nullopt );

    REQUIRE( getDouble( v, "f" ) == 1.5 );
    REQUIRE( getDouble( v, "n" ) == std::nullopt );
    REQUIRE( getBool( v, "b" ) == std::optional<bool>( true ) );
    REQUIRE( getBool( v, "i" ) == std::nullopt );

    REQUIRE( getString( v["arr"][0], "id" ) == std::optional<std::string>( "a" ) );
    REQUIRE( getInt32At( v["arr"], 1 ) == std::optional<std::int32_t>( 42 ) );
    REQUIRE( getStringAt( v["arr"], 1 ) == std::nullopt );
    REQUIRE( getInt32At( v["arr"], 5 ) == std::nullopt );
}
```

文件顶部补 `#include <QFile>`、`#include <QTemporaryDir>`。在 `tests/CMakeLists.txt` 里注册：

```cmake
sicnu_add_test( test_jsonio )
target_link_libraries( test_jsonio PRIVATE sicnu_jsonio )
```

**Step 6: 先失败，再通过**

```bash
cmake --preset dev-default
cmake --build build-dev -j2 --target test_jsonio
QT_QPA_PLATFORM=offscreen ctest --test-dir build-dev -R "jsonio" -j1 --output-on-failure
```

期望：TDD 的红阶段是把 `jsonio.cpp` 里的 `catch` 临时去掉后，500 层嵌套那一节以未捕获异常失败；
恢复 `catch` 后 `3 tests passed`。三个用例全绿才算通过。

**提交**：`feat(jsonio): add sicnu::jsonio, the single safe JSON entry point (#2315)`

---

## Task 2：收敛现有实现（DRY）

- `src/verify_adapters/bounded_io.cpp:91-120` 的 `parseJsonBounded` 改为调用 `jsonio::parseBounded( text, 128 )`，
  把 `ParseFailure` 映射回它原有的 `std::optional<Json::Value>` + `error` 签名。对外签名不变。
- `src/grader/grader_json.cpp:230-271` 的 `parseJsonStrict` 同样改为 `jsonio::parseBounded` 之上的薄封装，
  保留它对重复键等附加检查的那部分。

验证：`ctest -R "verify|grader" -j1` 全绿。**提交**：`refactor(json): route bounded_io and grader_json through sicnu::jsonio (#2315)`

---

## Task 3：迁移 15 个 issue 的入口

每个 issue 一个提交，流程相同：

1. 打开 issue 正文，在当前分支上重新定位 `path:line`。
2. 用 issue 正文里的复现输入写一个失败测试，断言的是**行为**：返回命名的错误、没有异常逸出、进程不终止。
3. 把入口换成 `jsonio::parseBounded` / `parseFileBounded`，裸取值换成类型取值。
4. `QT_QPA_PLATFORM=offscreen ctest --test-dir build-dev -R "<用例名>" -j1` 通过。
5. 提交，信息里带 issue 号。

| issue | 组件 | 现在的缺陷 | 改法 |
|---|---|---|---|
| #2270（P0） | harness `compile_workflow` | 用废弃的 `Json::Reader`，递归无界 | `parseBounded(text)`；失败时把 `failure` 映射成编译错误码，`detail` 进日志 |
| #2269（P0） | cartography 模板目录 | 条目 `id` 非字符串，应用启动时构造崩溃 | 每个条目 `getString(entry, "id")`；`nullopt` → 跳过该条目并记一条带文件名的错误，不中止目录加载 |
| #2271 | 会话检查点 | 废弃 `Json::Reader`，64 KiB 上限不限深度 | `parseBounded` |
| #2272 | `tool_call_dispatcher` 的 `parseJsonString` | 没设 `stackLimit` | `parseBounded`；`TooDeep` / `SyntaxError` → 工具调用返回命名错误 |
| #2273 | `curriculum_availability` 的 `parseFromStream` | 无 locale 钉、无 catch | 读成字符串（带上限）后 `parseBounded` |
| #2274 | 6 个部署目录 catalog | 未套用安全读取纪律 | `parseFileBounded(path, kMaxAdapterDocumentBytes)`（常量在 `src/verify_adapters/bounded_io.h`） |
| #2275 | lab loader | `spec_version` 用 `isDouble()+floor` | `getInt32`；`nullopt` 或不在支持范围 → 拒绝加载并报「spec_version 必须是整数」 |
| #2276 | lab step | `operator_id` / `action` 只查 `isMember` | `getString`；缺失或错型 → 该步骤标为不可执行 |
| #2277 | teaching 课程清单 | `id` 只查 `isMember` | `getString` |
| #2278 | teaching 会话 | `step_index ≥ 2^31` 时 `asInt()` 抛 `LogicError` | `getInt32`，越界按「超出会话范围」处理 |
| #2279 | agent `raster:set_band_composite` | 波段号 > `INT_MAX` 时 `asInt()` 抛 | `getInt32`，`nullopt` → 参数错误 |
| #2280 | cartography `slots[].accepts` | 非字符串，Compose 时抛未捕获异常 | `getString` 逐元素；错型 → 该 slot 报「accepts 必须是字符串」 |
| #2281 | grader lab rules | 只查存在不查类型，评分内核裸取值 | 规则字段全部走类型取值；错型 → 该规则不生效并记录 |
| #2302 | `cartography:compose` / `preflight` | 先 solve 后校验 | 把类型校验移到 solve 之前 |
| #2282 | `contract_inventory --census-check` | 对 exempt 条目的处理有误 | 先读 issue 正文确认它是否属于类型访问类；是则同法迁移，否则从本计划移出并在 REVIEW_LOG 说明 |

**建议的提交信息格式**：`fix(<component>): refuse <wrong input> by name (#<issue>)`

**每条的验收**：issue 正文的复现输入下，对应函数返回错误而不是抛异常；深嵌套输入返回 `TooDeep`；
`ctest -R "<该文件的用例标签>"` 全绿。

---

## Task 4：加一道漂移门禁，防止回流

新增 `tests/test_jsonio_gate.cpp`，扫描 `src/` 下第一方代码（排除 `src/core`、`src/gui`、`src/stubs` 等 vendored 目录），
断言：凡是直接构造 `Json::CharReaderBuilder`、`Json::Reader` 或 `Json::StreamWriterBuilder` 的文件，
必须出现在 `tests/jsonio_legacy_allowlist.txt` 里。

```cpp
#include <catch2/catch_test_macros.hpp>
#include <QDirIterator>
#include <QFile>
#include <QSet>
#include <QStringList>

#include <regex>

namespace
{
QStringList legacyJsonUsers( const QString &srcRoot )
{
    // Json::Reader is the deprecated recursive reader; CharReaderBuilder without
    // stackLimit is a stack overflow; both must go through sicnu::jsonio.
    const std::regex pattern( R"(Json::(Reader|CharReaderBuilder|StringBuilder)\b)" );
    QStringList hits;
    QDirIterator it( srcRoot, { "*.cpp", "*.h" }, QDir::Files, QDirIterator::Subdirectories );
    while ( it.hasNext() )
    {
        const QString path = it.next();
        if ( path.contains( "/src/core/" ) || path.contains( "/src/gui/" ) || path.contains( "/src/stubs/" )
             || path.contains( "/src/jsonio/" ) )
            continue;
        QFile file( path );
        if ( !file.open( QIODevice::ReadOnly ) )
            continue;
        const QByteArray text = file.readAll();
        if ( std::regex_search( text.constData(), pattern ) )
            hits << QDir( srcRoot ).relativeFilePath( path );
    }
    return hits;
}
}

TEST_CASE( "no first-party code parses JSON outside sicnu::jsonio", "[jsonio][gate]" )
{
    const QString srcRoot = QString( CMAKE_SOURCE_DIR ) + "/src";
    QSet<QString> allowlisted;
    QFile allowlist( QString( CMAKE_SOURCE_DIR ) + "/tests/jsonio_legacy_allowlist.txt" );
    REQUIRE( allowlist.open( QIODevice::ReadOnly ) );
    for ( const QByteArray &line : allowlist.readAll().split( '\n' ) )
        if ( !line.trimmed().isEmpty() && !line.startsWith( '#' ) )
            allowlisted << QString::fromLatin1( line.trimmed() );

    QStringList regressions;
    for ( const QString &hit : legacyJsonUsers( srcRoot ) )
        if ( !allowlisted.contains( hit ) )
            regressions << hit;

    INFO( "new direct jsoncpp users (add to sicnu::jsonio instead):\n" << regressions.join( '\n' ).toStdString() );
    REQUIRE( regressions.isEmpty() );
}
```

`CMAKE_SOURCE_DIR` 宏由 `sicnu_add_test()` 提供（`tests/CMakeLists.txt:126-158` 已定义）。
`tests/jsonio_legacy_allowlist.txt` 的初始内容 = Task 4 运行时 `legacyJsonUsers()` 输出的现有文件（60 多个），
一行一个，顶部注释写明「只减不增」。每迁移一个入口就从清单里删一行。

**提交**：`test(gate): forbid direct jsoncpp readers outside sicnu::jsonio (#2315)`

---

## Task 5：收尾（需要你批准的对外动作）

- `gh issue close <N> --comment "Fixed by <sha> in <PR#>"`，对 Task 3 表里每一条。
- 在 #2315 评论：库入口、门禁、允许清单剩余数量。
- 在 #2322（总索引）评论更新销账进度。

## 验收

- `ctest -R "jsonio" -j1`：库用例 3 个 + 门禁 1 个，全绿。
- 15 个 issue 各有一个带 issue 号的提交和一条关闭评论。
- `tests/jsonio_legacy_allowlist.txt` 的行数比初始值少至少 14。
- 深嵌套、错型、越界三类输入在全部迁移入口上都不再产生未捕获异常：每个入口的失败测试覆盖了这三类里 issue 提到的那一类。

## 延后项（写下来，本计划不做）

- `src/faultlab/util/canonical_json.cpp:80` 的第三份 `ClassicNumericLocale`：改用它时需要重跑 `#1447` 的跨主机摘要测试，单独一个提交。
- 允许清单里剩余的 50 多个直接使用 jsoncpp 的文件：按入口的风险逐批迁移，不设截止日期；门禁保证数量只减不增。
- `grader_json` 里对重复键的检查并入 `jsonio`：等有第二个调用方需要时再做。

## 自查

- 覆盖：#2315 要求的库（Task 1）、收敛（Task 2）、15 个 issue（Task 3）、防回流（Task 4）、销账（Task 5）。
- 占位符：`<N>`、`<sha>`、`<PR#>`、`<issue>`、`<component>` 是执行时才存在的值。
- 类型一致：`ParseFailure` 的 5 个枚举值在头文件、实现、测试里一致；`getInt32` 返回 `std::int32_t`，
  测试里与 `std::optional<std::int32_t>` 比较。
- 没有验证过的部分：`jsoncpp` 的 `isInt()` 对整数值 double 的接受行为按 1.9.x 源码判断，Task 1 Step 5 的测试
  `"fi":3.0` 一节会在第一次运行时证实或推翻它；推翻则删掉 `isIntegerLiteral` 里的 `isDouble` 判断并保留测试断言。
