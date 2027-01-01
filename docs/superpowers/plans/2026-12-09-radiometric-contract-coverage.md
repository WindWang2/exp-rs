# 实现计划：辐射量纲契约覆盖（从「有机制」到「有人用」）

> **For agentic workers:** 按 Task 顺序执行，每步先写失败测试再改实现。
> 描述符一变，两个派生产物就要重生成（Task 5），漏掉会让漂移门禁变红。
> 改动默认不拒绝任何今天能跑的输入（路线图 D2 取「告警」）；要改成拒绝，先问用户。

> 计划日期：2026-12-09 · 对应路线图：`docs/superpowers/specs/2026-12-09-land-then-harden-roadmap.md` Phase 2 第一项
> 状态：DONE_WITH_CONCERNS。preflight 与融合标记的代码完整；光谱指数算子里写输出标记的插入点只给到定位方法。

**Goal:** 让 `x-rs-contract radiometricState[]` 覆盖光学融合与光谱指数两条最常用链路，
让未标记的输入、Brovey 这类派生产物不再以「合法量纲」的身份静默通过 preflight。

**Architecture:** 三处改动，共用一个小助手。
(1) `algorithm_preflight`：端口声明了量纲契约而数据集没有标记时，报有名字的 `radiometric_state_unmarked`
（默认进 `warnings`；端口声明 `radiometricStateRequired` 时进 `compatibility.issues`，`valid = false`）。
(2) 两个算子声明契约，并在输出上写诚实的标记：光谱指数写词表里已有的 `indices`；
融合除 Gram-Schmidt 外清除量纲标记、改写 `SICNU_DERIVED_PRODUCT`。
(3) 重生成描述符的派生产物。

**Tech Stack:** C++20、GDAL（`GDALOpenEx` 更新模式、`GDALSetMetadataItem`）、jsoncpp、Catch2 v3、Qt（`QTemporaryDir`）。

## 已知事实（读码得到）

| 事实 | 位置 |
|---|---|
| 未标记输入直接 `continue` | `src/processing/framework/algorithm_preflight.cpp:494-495` |
| `radiometricState` 只在数据集带 `SICNU_RADIOMETRIC_STATE` 时写入探测结果 | `algorithm_preflight.cpp:159-165`（本地）、`:225-226`（远程） |
| `bandCount` 只在数据集成功打开后写入 | `algorithm_preflight.cpp:195`、`:474` |
| 兼容性问题进 `compatibility.issues`，非空即 `valid = false` | `algorithm_preflight.cpp:530-532` |
| `warnings` 数组在 `:653` 声明，晚于量纲循环 | `algorithm_preflight.cpp:653` |
| `addIssue` 生成 `{code, message}` | `algorithm_preflight.cpp:235-241` |
| 词表有 `indices`，没有「目视派生产物」 | `src/core/radiometric_state.h:49-62` |
| 融合算子 `pan`、`ms` 无契约 | `src/operators/rs/rs_image_fusion_operator.cpp:33-34` |
| 光谱指数算子 `input` 无契约，已包含 `satellite_products.h` | `rs_spectral_index_operator.cpp:87`、`:13` |
| Brovey 输出约等于 1/n | `src/processing/algorithms/image_fusion.cpp:199` |
| 融合方法集合 | `rs_image_fusion_operator.cpp:24-26`：linear、brovey、pca、ihs、gram_schmidt、hpf |
| 契约声明的现成写法 | `src/operators/rs/rs_change_detection_operator.cpp:71-81` |

---

## Task 1：preflight 给「未标记」一个名字

**Step 1: 失败测试**

追加到 `tests/test_preflight.cpp`（放在现有的 `preflightAdapter checks same-grid and radiometric contracts` 之后，
复用它上面已有的 `writeRaster`、`ContractStubAdapter`、`preflightAdapter`）：

```cpp
TEST_CASE( "preflightAdapter names an unmarked input on a radiometric-contracted port", "[processing][preflight]" )
{
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );

    const QString raster = tmp.path() + "/unmarked.tif";
    writeRaster( raster, 16, 16, 1.0f ); // no SICNU_RADIOMETRIC_STATE

    AlgorithmDescriptor desc;
    desc.id = "stub:radiometric-unmarked";

    PortDescriptor inA;
    inA.name = "a";
    inA.type = DataType::Raster;
    inA.required = true;
    inA.rsContract["dataKind"] = "raster";
    inA.rsContract["radiometricState"].append( "toa_reflectance" );
    desc.inputs.push_back( inA );

    Json::Value params( Json::objectValue );
    params["a"] = raster.toStdString();

    SECTION( "report-only by default: still valid, the warning has a name" )
    {
        ContractStubAdapter adapter( "stub:radiometric-unmarked", desc );
        const Json::Value preflight = preflightAdapter( adapter, params );

        REQUIRE( preflight["valid"].asBool() == true );
        REQUIRE( preflight["compatibility"]["ok"].asBool() == true );
        bool found = false;
        for ( const Json::Value &warning : preflight["warnings"] )
            if ( warning["code"].asString() == "radiometric_state_unmarked" )
                found = true;
        REQUIRE( found );
    }

    SECTION( "radiometricStateRequired turns the unknown into a blocker" )
    {
        desc.inputs[0].rsContract["radiometricStateRequired"] = true;
        ContractStubAdapter strictAdapter( "stub:radiometric-unmarked", desc );
        const Json::Value preflight = preflightAdapter( strictAdapter, params );

        REQUIRE( preflight["valid"].asBool() == false );
        REQUIRE( preflight["compatibility"]["ok"].asBool() == false );
        REQUIRE( preflight["compatibility"]["issues"][0]["code"].asString()
                 == "radiometric_state_unmarked" );
    }
}
```

**Step 2: 确认它失败**

```bash
cmake --build build-dev -j2 --target test_preflight
QT_QPA_PLATFORM=offscreen ctest --test-dir build-dev -R "names an unmarked input" -j1 --output-on-failure
```

期望：失败，断言信息是 `found` 为 false（第一节）；第二节的 `valid` 为 true。

**Step 3: 实现**

文件：`src/processing/framework/algorithm_preflight.cpp`。把 `:485-495` 的循环开头替换为：

```cpp
  // Radiometric-state contract (x-rs-contract radiometricState[]).
  Json::Value unmarkedRadiometric( Json::arrayValue );
  for ( const auto &port : desc.inputs )
  {
    if ( !port.rsContract.isObject() || !params.isMember( port.name ) )
      continue;
    const auto &contract = port.rsContract;
    if ( !contract.isMember( "radiometricState" ) || !contract["radiometricState"].isArray() )
      continue;
    const Json::Value &info = datasets[port.name];
    if ( !info.isMember( "radiometricState" ) )
    {
      // A probed dataset without SICNU_RADIOMETRIC_STATE is an unknown, not an
      // "anything goes". Inputs that were never probed are handled by the
      // existence checks below. Report-only unless the port opts in with
      // radiometricStateRequired.
      if ( info.isMember( "bandCount" ) )
      {
        const bool required = contract.isMember( "radiometricStateRequired" )
                              && contract["radiometricStateRequired"].asBool();
        addIssue( required ? compatIssues : unmarkedRadiometric,
                  "radiometric_state_unmarked",
                  "Input '" + port.name + "' carries no radiometric state "
                  "(SICNU_RADIOMETRIC_STATE) although this algorithm constrains "
                  "it. Calibrate the input or mark its state first." );
      }
      continue;
    }
```

循环其余部分不变。然后在 `:653` 的 `Json::Value warnings( Json::arrayValue );` 之后加：

```cpp
  for ( const auto &issue : unmarkedRadiometric )
    warnings.append( issue );
```

**Step 4: 通过并确认没有连带破坏**

```bash
cmake --build build-dev -j2 --target test_preflight test_agent_golden_workflow
QT_QPA_PLATFORM=offscreen ctest --test-dir build-dev -R "preflight|golden" -j1
```

期望：全绿。特别看 `preflightAdapter checks same-grid and radiometric contracts` 的「Matching grid passes」
仍是 `valid == true`（未标记只告警，所以不变）。

**提交**：`feat(preflight): name the unmarked-input case as radiometric_state_unmarked`

---

## Task 2：输出标记助手（新文件，可独立测试）

**Step 1: `src/operators/rs/radiometric_provenance.h`**

```cpp
#pragma once

#include <string>

namespace sicnu::operators::rs
{

/// Reopens path in update mode and sets one dataset metadata item.
/// Returns false with error filled when the dataset cannot be reopened or the
/// driver refuses metadata; the raster itself is left untouched.
bool setOutputMetadata( const std::string &path, const std::string &key,
                        const std::string &value, std::string &error );

/// Same, removing the item (value == nullptr).
bool clearOutputMetadata( const std::string &path, const std::string &key, std::string &error );

/// Reads one dataset metadata item; empty string when absent or unreadable.
std::string readDatasetMetadata( const std::string &path, const std::string &key );

}
```

**Step 2: `src/operators/rs/radiometric_provenance.cpp`**

```cpp
#include "operators/rs/radiometric_provenance.h"

#include <gdal.h>
#include <cpl_error.h>

namespace sicnu::operators::rs
{
namespace
{

bool rewriteMetadata( const std::string &path, const std::string &key, const char *value,
                      std::string &error )
{
    CPLErrorReset();
    GDALDatasetH ds = GDALOpenEx( path.c_str(), GDAL_OF_RASTER | GDAL_OF_UPDATE, nullptr, nullptr, nullptr );
    if ( !ds )
    {
        error = "cannot reopen for update: " + std::string( CPLGetLastErrorMsg() );
        return false;
    }
    const CPLErr rc = GDALSetMetadataItem( ds, key.c_str(), value, nullptr );
    GDALClose( ds );
    if ( rc != CE_None )
    {
        error = "driver refused metadata item '" + key + "': " + CPLGetLastErrorMsg();
        return false;
    }
    return true;
}

} // namespace

bool setOutputMetadata( const std::string &path, const std::string &key, const std::string &value,
                        std::string &error )
{
    return rewriteMetadata( path, key, value.c_str(), error );
}

bool clearOutputMetadata( const std::string &path, const std::string &key, std::string &error )
{
    return rewriteMetadata( path, key, nullptr, error );
}

std::string readDatasetMetadata( const std::string &path, const std::string &key )
{
    GDALDatasetH ds = GDALOpenEx( path.c_str(), GDAL_OF_RASTER | GDAL_OF_READONLY, nullptr, nullptr, nullptr );
    if ( !ds )
        return {};
    const char *value = GDALGetMetadataItem( ds, key.c_str(), nullptr );
    const std::string result = value ? value : "";
    GDALClose( ds );
    return result;
}

} // namespace sicnu::operators::rs
```

把 `radiometric_provenance.cpp` 加进 `sicnu_operators` 的源列表
（`git grep -n 'rs_sar_calibrate_operator.cpp' -- src` 找到该列表所在的那一个 CMake 文件）。

**Step 3: 测试 `tests/test_radiometric_provenance.cpp`**

```cpp
#include <catch2/catch_test_macros.hpp>
#include "operators/rs/radiometric_provenance.h"

#include <QTemporaryDir>
#include <gdal_priv.h>

#include <memory>

using namespace sicnu::operators::rs;

namespace
{

std::string makeTiff( const QString &path, const char *state )
{
    GDALDriver *driver = GetGDALDriverManager()->GetDriverByName( "GTiff" );
    REQUIRE( driver );
    GDALDataset *ds = driver->Create( path.toUtf8().constData(), 2, 2, 1, GDT_Byte, nullptr );
    REQUIRE( ds );
    if ( state )
        ds->SetMetadataItem( "SICNU_RADIOMETRIC_STATE", state );
    GDALClose( ds );
    return path.toStdString();
}

} // namespace

TEST_CASE( "radiometric provenance helper sets, clears and reads dataset metadata", "[operators][radiometric]" )
{
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const std::string path = makeTiff( tmp.path() + "/a.tif", "surface_reflectance" );
    std::string error;

    REQUIRE( readDatasetMetadata( path, "SICNU_RADIOMETRIC_STATE" ) == "surface_reflectance" );

    REQUIRE( setOutputMetadata( path, "SICNU_DERIVED_PRODUCT", "image_fusion:brovey", error ) );
    REQUIRE( readDatasetMetadata( path, "SICNU_DERIVED_PRODUCT" ) == "image_fusion:brovey" );

    REQUIRE( clearOutputMetadata( path, "SICNU_RADIOMETRIC_STATE", error ) );
    REQUIRE( readDatasetMetadata( path, "SICNU_RADIOMETRIC_STATE" ).empty() );

    REQUIRE_FALSE( setOutputMetadata( tmp.path().toStdString() + "/missing.tif", "k", "v", error ) );
    REQUIRE_FALSE( error.empty() );
}
```

在 `tests/CMakeLists.txt` 注册：`sicnu_add_test( test_radiometric_provenance )`
（`sicnu_add_test` 已链接 `sicnu_operators`）。

**Step 4: 构建、运行、提交**

```bash
cmake --build build-dev -j2 --target test_radiometric_provenance
QT_QPA_PLATFORM=offscreen ctest --test-dir build-dev -R "radiometric provenance helper" -j1
```

期望：`1 test passed`。**提交**：`feat(operators): add the raster provenance metadata helper`

---

## Task 3：两个算子声明契约

**Step 1: 光谱指数**

文件：`src/operators/rs/rs_spectral_index_operator.cpp`，第 87 行之后：

```cpp
    // Radiometric contract: the four optical states are accepted. SAR and
    // thermal states are refused (radiometric_state_mismatch); an unmarked
    // raster is reported (radiometric_state_unmarked) and still runs.
    {
        Json::Value states(Json::arrayValue);
        states.append(SatelliteProducts::kRadiometricStateDigitalNumber);
        states.append(SatelliteProducts::kRadiometricStateRadiance);
        states.append(SatelliteProducts::kRadiometricStateToaReflectance);
        states.append(SatelliteProducts::kRadiometricStateSurfaceReflectance);
        props["input"]["x-rs-contract"]["radiometricState"] = states;
    }
```

**Step 2: 融合**

文件：`src/operators/rs/rs_image_fusion_operator.cpp`。顶部加 `#include "processing/algorithms/satellite_products.h"`，
第 34 行之后：

```cpp
    for (const char *port : { "pan", "ms" })
    {
        Json::Value states(Json::arrayValue);
        states.append(SatelliteProducts::kRadiometricStateDigitalNumber);
        states.append(SatelliteProducts::kRadiometricStateRadiance);
        states.append(SatelliteProducts::kRadiometricStateToaReflectance);
        states.append(SatelliteProducts::kRadiometricStateSurfaceReflectance);
        props[port]["x-rs-contract"]["radiometricState"] = states;
    }
```

**Step 3: 端到端测试**

追加到 `tests/test_preflight.cpp`：

```cpp
TEST_CASE( "optical fusion and spectral index declare a radiometric contract", "[processing][preflight]" )
{
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString unmarked = tmp.path() + "/unmarked.tif";
    writeRaster( unmarked, 16, 16, 1.0f );
    const QString sar = tmp.path() + "/sar.tif";
    writeRaster( sar, 16, 16, 1.0f );

    GDALDatasetH ds = GDALOpen( sar.toUtf8().constData(), GA_Update );
    REQUIRE( ds );
    GDALSetMetadataItem( ds, "SICNU_RADIOMETRIC_STATE", "sigma0", nullptr );
    GDALClose( ds );

    const char *fusion = "rs:image_fusion";        // rs_image_fusion_operator.h:33
    const char *spectralIndex = "rs:spectral_index"; // rs_spectral_index_operator.cpp:645

    SECTION( "spectral index: unmarked is warned, SAR is refused" )
    {
        Json::Value params( Json::objectValue );
        params["input"] = unmarked.toStdString();
        params["output"] = ( tmp.path() + "/ndvi.tif" ).toStdString();
        Json::Value preflight = preflightAlgorithm( spectralIndex, params );
        REQUIRE( preflight["valid"].asBool() == true );
        bool found = false;
        for ( const Json::Value &warning : preflight["warnings"] )
            if ( warning["code"].asString() == "radiometric_state_unmarked" )
                found = true;
        REQUIRE( found );

        params["input"] = sar.toStdString();
        preflight = preflightAlgorithm( spectralIndex, params );
        REQUIRE( preflight["valid"].asBool() == false );
        REQUIRE( preflight["compatibility"]["ok"].asBool() == false );
        REQUIRE( preflight["compatibility"]["issues"][0]["code"].asString() == "radiometric_state_mismatch" );
    }

    SECTION( "image fusion: unmarked is warned on both ports" )
    {
        Json::Value params( Json::objectValue );
        params["pan"] = unmarked.toStdString();
        params["ms"] = unmarked.toStdString();
        params["output"] = ( tmp.path() + "/fused.tif" ).toStdString();
        const Json::Value preflight = preflightAlgorithm( fusion, params );
        int count = 0;
        for ( const Json::Value &warning : preflight["warnings"] )
            if ( warning["code"].asString() == "radiometric_state_unmarked" )
                ++count;
        REQUIRE( count == 2 );
    }
}
```

两个 ID 已对着源码核对（见代码注释里的位置）。
`GA_ReadOnly` 来自 `gdal_priv.h`（`tests/test_preflight.cpp` 已包含 GDAL 头，文件里 `GDALOpen` 的用法照抄 `:352-364`）。

**提交**：`feat(operators): declare the radiometric contract on image fusion and spectral index`

---

## Task 4：输出写诚实的标记

**Step 1: 融合**

文件：`src/operators/rs/rs_image_fusion_operator.cpp`。顶部加 `#include "operators/rs/radiometric_provenance.h"`。
在调用 `ImageFusion::processNativeFusion` 之前读出 MS 的状态，成功之后写标记。

在 `QString errorMessage;`（现第 174 行）之前加：

```cpp
    std::string msState;
    {
        GdalDatasetWrapper msStateProbe;
        if (msStateProbe.open(QString::fromStdString(msPath))) {
            if (const char *state = GDALGetMetadataItem(
                    static_cast<GDALDatasetH>(msStateProbe.dataset()),
                    SatelliteProducts::kRadiometricStateKey, nullptr))
                msState = state;
        }
    }
```

在 `processNativeFusion` 的失败检查之后、`context.throwIfCancelled()`（现第 187 行）之前加：

```cpp
    // The fused raster is not in any radiometric unit the vocabulary names:
    // Brovey divides by the band count (image_fusion.cpp), IHS swaps intensity
    // for the pan band. Only Gram-Schmidt keeps the MS spectral statistics, so
    // only it may inherit the MS state. Everything else loses the state and
    // gets a derived-product marker, which preflight then reports on
    // radiometric-contracted ports.
    {
        std::string provenanceError;
        const bool keepsMsState = method == "gram_schmidt" && !msState.empty();
        const bool marked = keepsMsState
            ? setOutputMetadata(outputPath, SatelliteProducts::kRadiometricStateKey, msState, provenanceError)
            : clearOutputMetadata(outputPath, SatelliteProducts::kRadiometricStateKey, provenanceError);
        if (!marked)
            context.logWarning("Fused raster written, but its radiometric provenance was not set: "
                               + provenanceError);
        else if (!setOutputMetadata(outputPath, "SICNU_DERIVED_PRODUCT",
                                    std::string("image_fusion:") + method, provenanceError))
            context.logWarning("Fused raster written, but SICNU_DERIVED_PRODUCT was not set: "
                               + provenanceError);
    }
```

**Step 2: 融合标记的测试**

追加到 `tests/test_radiometric_provenance.cpp`，驱动真实的融合算子走一遍。
按 `tests/test_image_fusion.cpp` 与 `tests/test_fusion_quality_report.cpp` 里调用融合算子的写法组织，
输入是 Task 2 的 `makeTiff` 生成的两幅 4×4 双波段小图（MS 预先写 `SICNU_RADIOMETRIC_STATE=surface_reflectance`），
对 `method` 取 `brovey` 和 `gram_schmidt` 各跑一次，断言：

| method | `SICNU_RADIOMETRIC_STATE` | `SICNU_DERIVED_PRODUCT` |
|---|---|---|
| brovey | 空 | `image_fusion:brovey` |
| gram_schmidt | `surface_reflectance` | `image_fusion:gram_schmidt` |
| linear（MS 未标记） | 空 | `image_fusion:linear` |

**Step 3: 光谱指数**

文件：`src/operators/rs/rs_spectral_index_operator.cpp`。在输出数据集已经关闭之后、
第 1301 行 `Json::Value result(Json::objectValue);` 之前，离输出写出最近的位置加：

```cpp
    {
        std::string provenanceError;
        if (!setOutputMetadata(outputPath, SatelliteProducts::kRadiometricStateKey, "indices", provenanceError))
            context.logWarning("Index raster written, but SICNU_RADIOMETRIC_STATE=indices was not set: "
                               + provenanceError);
    }
```

插入点的判断方法：从第 1301 行往上找第一个输出流或数据集的关闭语句，紧跟其后。
dNBR 这类双时相指数同样写 `indices`（词表里 `SpectralIndices` 的注释是「never re-calibrates」，与之一致）。

**Step 4: 构建、运行、提交**

```bash
cmake --build build-dev -j2 --target sicnu_operators test_radiometric_provenance
QT_QPA_PLATFORM=offscreen ctest --test-dir build-dev -R "radiometric|preflight" -j1
```

**提交**：`feat(operators): write honest radiometric provenance on fusion and index outputs`

---

## Task 5：重生成派生产物（漏了门禁会红）

描述符的 `props` 多了 `x-rs-contract.radiometricState`，以下三个产物必须跟上：

```bash
cmake --build build-dev -j2 --target surface_snapshot_regen
cmake --build build-dev -j2
ctest --test-dir build-dev -R "surface|D8|capability|R25" -j1
```

capability sidecar 的生成器是按根目录参数化的（`data/processing/algorithm_meta/capability/*.json`），
用 `build-dev` 里的生成目标跑一次。注意记忆里的两个坑：
D8 漂移测试里 `io.parameters[].default` 是字符串 `"true"`；surface 投影丢弃 ARRAY 默认值、保留标量默认值。
`radiometricState` 是数组，不会被当成默认值，但要跑一遍确认。

**提交**：`chore(capabilities): regenerate descriptor sidecars for the radiometric contract`

---

## Task 6：文档与销账（需要你批准的对外动作）

- `git grep -n radiometricState -- docs` 找到契约文档，补上 `radiometric_state_unmarked` 与 `radiometricStateRequired` 的说明。
- 在 ADR 0158（量纲状态机）所在目录追加一条简短的修订说明文件或在其正文加一段：
  融合产物的状态处理规则（Gram-Schmidt 继承，其余清除并写 `SICNU_DERIVED_PRODUCT`）。不新增 ADR 编号。
- 报告核实出的这一项没有对应的开放 issue；提交后由你决定是否立一个「量纲契约覆盖」跟踪 issue 并关联 PR。

## 验收

- `ctest -R "radiometric|preflight"` 全绿，新增用例 4 个（preflight 2、helper 1、融合标记 1）。
- 未标记的栅格喂给两个算子：preflight 结果的 `warnings` 里有 `radiometric_state_unmarked`，`valid` 仍为 true。
- 标成 `sigma0` 的栅格喂给光谱指数：`valid = false`，`radiometric_state_mismatch`。
- Brovey 输出重新打开后没有 `SICNU_RADIOMETRIC_STATE`，有 `SICNU_DERIVED_PRODUCT=image_fusion:brovey`。
- 漂移门禁全绿。

## 延后项（写下来，本计划不做）

- **把光谱指数的未标记输入升级为拒绝**：需要产品决定（D2 的另一半）。告警跑两周后看数量。
- **「目视派生产物」进词表**：现在用「无状态 + `SICNU_DERIVED_PRODUCT`」表达。只有当第二个消费者需要区分
  「融合产物」和「任何未标记栅格」时，才给 `RadiometricUnit` 加枚举并写 ADR。
- **`validateBandPreflight` / `setLayerRadiometricState` 接入生产调用方**：这两个函数目前只有测试调用。
  接入点在图层加载路径（`src/app` 的栅格图层创建），属于 UI 侧改动，和 `src/app` 的 P1 一起排。
- **其余光学算子的契约声明**：按 `git grep -L 'radiometricState' -- 'src/operators/rs/rs_*_operator.cpp'` 的结果分批补。

## 自查

- 覆盖：路线图 §9 的前三行（未标记、Brovey 派生、光谱指数输出）各有 Task；派生产物重生成（Task 5）；文档（Task 6）。
- 占位符：没有。光谱指数算子里写输出标记的插入点给的是定位方法而不是行号，因为那一处输出写出代码我没有读到。
- 类型一致：`SatelliteProducts::kRadiometricStateKey` 在 `satellite_products.h:212`，命名空间是顶层的 `SatelliteProducts`；
  `setOutputMetadata` 的签名在头文件、实现、调用处一致（`std::string &error`）。
- 没有验证过的部分：`GdalDatasetWrapper::dataset()` 返回 `void *`（`algorithm_preflight.cpp:159` 的用法），
  融合算子那段把它转成 `GDALDatasetH` 后传给 `GDALGetMetadataItem`，第一次构建时确认。
