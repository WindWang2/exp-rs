# 实现计划：表达式校验从恒真改为真校验

> **For agentic workers:** 按 Task 顺序执行，先写失败测试再改实现。
> 改动只落在一个已编译的桩单元和它的测试上，不引入 Qsci，不动被移出构建的上游文件。

> 计划日期：2026-12-09 · 对应路线图：`docs/superpowers/specs/2026-12-09-land-then-harden-roadmap.md` Phase 2 第二项
> 状态：DONE_WITH_CONCERNS。代码完整但没有编译过；用到的两个 API 已对着 `src/core` 与 `src/gui` 的头文件核对过。

**Goal:** `QgsExpressionLineEdit` 是用户输入 QGIS 表达式的入口。它现在的桩不创建任何输入控件，
`isValidExpression()` 和 `isExpressionValid()` 恒真。任何依赖它把关的调用方都在 fail-open。
改完后它有真实的单行输入、真校验、非法时的可见提示，以及一个不阻塞事件循环的多行编辑对话框。

**Architecture:** 上游的 `src/gui/qgsexpressionlineedit.cpp` 被移出构建（`src/gui/CMakeLists.txt:1979`），
类由 `src/gui/antigravity_codeeditor_stubs.cpp:331-363` 的桩实现。类声明 `src/gui/qgsexpressionlineedit.h` 不动，
成员 `mLineEdit`（`QgsFilterLineEdit *`，其实现文件在构建里）和 `mButton`（`QToolButton *`）本来就声明了，只是没被创建。
本计划在同一个桩单元里把它们创建出来并接上信号。校验直接用 qgis_core 的 `QgsExpression::checkExpression`。

**Tech Stack:** C++、Qt6 Widgets（`QgsFilterLineEdit`、`QToolButton`、非模态 `QDialog::open()`）、qgis_core（`QgsExpression`）、Catch2 v3。

## 已知事实（读码得到）

| 事实 | 位置 |
|---|---|
| 桩的构造函数只建了一个空 `QHBoxLayout` | `src/gui/antigravity_codeeditor_stubs.cpp:333-339` |
| `expression()` 读的是一个动态属性，`isValidExpression` 直接 `return true` | 同文件 `:347-348` |
| `isExpressionValid` 直接 `return true`，`editExpression()` 为空 | 同文件 `:360-362` |
| 类声明已有 `mLineEdit`、`mButton`、`mExpressionContext` 等成员和 `expressionChanged` 信号 | `src/gui/qgsexpressionlineedit.h` |
| `QgsFilterLineEdit` 是 `QLineEdit` 的子类，实现文件在构建里 | `src/gui/qgsfilterlineedit.h:74`；`src/gui/CMakeLists.txt:680` |
| 现有测试只断言 `objectName`、`setExpression`/`expression()` 往返和对话框标题 | `tests/test_codeeditor_stubs.cpp:72-82` |
| 测试目标 `test_codeeditor_stubs` 用 `sicnu_add_test` 注册 | `tests/CMakeLists.txt:782` |

---

## Task 1：写失败的测试

文件：`tests/test_codeeditor_stubs.cpp`。顶部补：

```cpp
#include <QDialog>
#include <QDialogButtonBox>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QToolButton>
```

在 `SECTION( "QgsExpressionLineEdit" )`（第 72 行起）现有断言之后加两节：

```cpp
        SECTION( "validates what the user typed" )
        {
            QgsExpressionLineEdit edit;

            QLineEdit *line = edit.findChild<QLineEdit *>();
            REQUIRE( line != nullptr );

            edit.setExpression( QStringLiteral( "\"name\" = 'x'" ) );
            REQUIRE( edit.expression() == QStringLiteral( "\"name\" = 'x'" ) );
            REQUIRE( line->text() == QStringLiteral( "\"name\" = 'x'" ) );
            REQUIRE( edit.isValidExpression() );
            REQUIRE( line->toolTip().isEmpty() );

            QString error;
            edit.setExpression( QStringLiteral( "\"name\" = " ) );
            REQUIRE_FALSE( edit.isValidExpression( &error ) );
            REQUIRE_FALSE( error.isEmpty() );
            REQUIRE_FALSE( line->toolTip().isEmpty() );
        }

        SECTION( "the button opens a non-blocking editor that refuses invalid text" )
        {
            QgsExpressionLineEdit edit;
            edit.setExpression( QStringLiteral( "\"name\" = 'a'" ) );

            auto *button = edit.findChild<QToolButton *>();
            REQUIRE( button != nullptr );
            button->click();

            auto *dialog = edit.findChild<QDialog *>();
            REQUIRE( dialog != nullptr );
            auto *editor = dialog->findChild<QPlainTextEdit *>();
            auto *ok = dialog->findChild<QDialogButtonBox *>()->button( QDialogButtonBox::Ok );
            REQUIRE( editor != nullptr );
            REQUIRE( ok != nullptr );
            REQUIRE( ok->isEnabled() );

            editor->setPlainText( QStringLiteral( "\"name\" =" ) );
            REQUIRE_FALSE( ok->isEnabled() );

            editor->setPlainText( QStringLiteral( "\"name\" = 'b'" ) );
            REQUIRE( ok->isEnabled() );
            dialog->accept();
            REQUIRE( edit.expression() == QStringLiteral( "\"name\" = 'b'" ) );
        }
```

运行：

```bash
cmake --build build-dev -j2 --target test_codeeditor_stubs
QT_QPA_PLATFORM=offscreen ctest --test-dir build-dev -R "Trimmed GUI widget stubs" -j1 --output-on-failure
```

期望：失败。第一节 `line != nullptr` 不成立；第二节 `button != nullptr` 不成立。

---

## Task 2：实现

文件：`src/gui/antigravity_codeeditor_stubs.cpp`。把 `:331-363`（从 `// --- QgsExpressionLineEdit ---` 到
`bool QgsExpressionLineEdit::isExpressionValid` 那一行）整体替换为：

```cpp
// --- QgsExpressionLineEdit ---
#include "qgsexpressionlineedit.h"
#include "qgsfilterlineedit.h"
#include <qgsexpression.h>
#include <QDialog>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QPlainTextEdit>
#include <QToolButton>
#include <QVBoxLayout>

QgsExpressionLineEdit::QgsExpressionLineEdit( QWidget *parent )
  : QWidget( parent )
{
  auto *l = new QHBoxLayout( this );
  l->setContentsMargins( 0, 0, 0, 0 );
  mLineEdit = new QgsFilterLineEdit( this );
  l->addWidget( mLineEdit );
  mButton = new QToolButton( this );
  mButton->setObjectName( QStringLiteral( "mButton" ) );
  mButton->setText( QStringLiteral( "…" ) );
  mButton->setToolTip( tr( "Open expression editor" ) );
  l->addWidget( mButton );
  connect( mLineEdit, &QLineEdit::textChanged, this,
           [this]( const QString &text ) { expressionEdited( text ); } );
  connect( mButton, &QToolButton::clicked, this, &QgsExpressionLineEdit::editExpression );
}

QgsExpressionLineEdit::~QgsExpressionLineEdit() = default;

void QgsExpressionLineEdit::setExpressionDialogTitle( const QString &title ) { mExpressionDialogTitle = title; }
void QgsExpressionLineEdit::setMultiLine( bool ) {}
QString QgsExpressionLineEdit::expectedOutputFormat() const { return mExpectedOutputFormat; }
void QgsExpressionLineEdit::setExpectedOutputFormat( const QString &expected ) { mExpectedOutputFormat = expected; }
void QgsExpressionLineEdit::setGeomCalculator( const QgsDistanceArea & ) {}
void QgsExpressionLineEdit::setLayer( QgsVectorLayer *layer ) { mLayer = layer; }
QString QgsExpressionLineEdit::expression() const { return mLineEdit ? mLineEdit->text() : QString(); }
bool QgsExpressionLineEdit::isValidExpression( QString *expressionError ) const
{
  if ( !mLineEdit )
    return true;
  QString error;
  const bool valid = QgsExpression::checkExpression( mLineEdit->text(), nullptr, error );
  if ( expressionError )
    *expressionError = error;
  return valid;
}
void QgsExpressionLineEdit::registerExpressionContextGenerator( const QgsExpressionContextGenerator *g ) { mExpressionContextGenerator = g; }
void QgsExpressionLineEdit::setExpression( const QString &expression )
{
  // Kept for readers of the dynamic property that the first stub introduced.
  setProperty( "_qgs_expression", expression );
  if ( mLineEdit )
    mLineEdit->setText( expression );
  updateLineEditStyle( expression );
  emit expressionChanged( expression );
}
void QgsExpressionLineEdit::changeEvent( QEvent *event ) { QWidget::changeEvent( event ); }
void QgsExpressionLineEdit::expressionEdited( const QString &expression )
{
  // The line edit already holds this text; do not call setExpression() here,
  // it would rewrite the caret while the user is typing.
  updateLineEditStyle( expression );
  emit expressionChanged( expression );
}
void QgsExpressionLineEdit::expressionEdited() {}
bool QgsExpressionLineEdit::isExpressionValid( const QString &expressionStr )
{
  QString error;
  return QgsExpression::checkExpression( expressionStr, mExpressionContext, error );
}

void QgsExpressionLineEdit::editExpression()
{
  if ( !mLineEdit )
    return;
  // Non-modal on purpose: open() never spins a nested event loop the way
  // QDialog::exec() does, so callers that reach this from a worker-driven
  // slot cannot be re-entered.
  auto *dialog = new QDialog( this );
  dialog->setAttribute( Qt::WA_DeleteOnClose );
  dialog->setWindowTitle( mExpressionDialogTitle.isEmpty() ? tr( "Expression Builder" ) : mExpressionDialogTitle );
  auto *layout = new QVBoxLayout( dialog );
  auto *editor = new QPlainTextEdit( dialog );
  editor->setObjectName( QStringLiteral( "mMultiLineEditor" ) );
  editor->setPlainText( mLineEdit->text() );
  layout->addWidget( editor );
  auto *buttons = new QDialogButtonBox( QDialogButtonBox::Ok | QDialogButtonBox::Cancel, dialog );
  layout->addWidget( buttons );
  auto *ok = buttons->button( QDialogButtonBox::Ok );
  const auto syncOk = [editor, ok] {
    QString error;
    ok->setEnabled( QgsExpression::checkExpression( editor->toPlainText(), nullptr, error ) );
  };
  connect( editor, &QPlainTextEdit::textChanged, dialog, syncOk );
  connect( buttons, &QDialogButtonBox::accepted, dialog, &QDialog::accept );
  connect( buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject );
  connect( dialog, &QDialog::finished, this, [this, editor]( int result ) {
    if ( result == QDialog::Accepted )
      setExpression( editor->toPlainText() );
  } );
  syncOk();
  dialog->open();
}

void QgsExpressionLineEdit::updateLineEditStyle( const QString &expression )
{
  if ( !mLineEdit )
    return;
  QString error;
  if ( QgsExpression::checkExpression( expression, nullptr, &error ) )
  {
    mLineEdit->setToolTip( QString() );
    mLineEdit->setStyleSheet( QString() );
  }
  else
  {
    mLineEdit->setToolTip( error );
    mLineEdit->setStyleSheet( QStringLiteral( "background-color: rgba( 255, 205, 205, 200 );" ) );
  }
}
```

与旧桩相比的行为变化只有三处，其余签名和语义不变：
`expression()` 改读输入框；`isValidExpression` / `isExpressionValid` 改为真校验；
`editExpression()` 从空实现变成打开对话框。
`setExpression()` 仍然发 `expressionChanged`，旧桩的调用方不受影响。

构建并运行：

```bash
cmake --build build-dev -j2 --target test_codeeditor_stubs
QT_QPA_PLATFORM=offscreen ctest --test-dir build-dev -R "Trimmed GUI widget stubs" -j1 --output-on-failure
```

期望：`1 test passed`。

**提交**：`fix(gui): make QgsExpressionLineEdit a real validating editor (#290)`

---

## Task 3：确认调用方没有被新行为弄坏

桩在 `qgis_gui` 里，改它要重编依赖它的全部目标。

```bash
cmake --build build-dev -j2
QT_QPA_PLATFORM=offscreen ctest --test-dir build-dev -R "expression|stub|widget" -j1
QT_QPA_PLATFORM=offscreen ctest --test-dir build-dev -LE "SLOW|LONG_RUN|tier=platform" -j1
```

期望：全绿。要留意的失败类型是「某个界面原来靠恒真通过校验，现在被拦下」。
出现这种失败不是回归，是它第一次被校验拦住：按实际情况修那个界面的默认表达式，不在本计划里放宽校验。
每修一处，在提交信息里写明是哪一个界面。

**提交**（如有）：`fix(<view>): correct the default expression that validation now refuses`

---

## Task 4：把范围边界写下来

在 `src/gui/antigravity_codeeditor_stubs.cpp` 文件顶部的说明注释里加一段（位置：现有 `Issue #290` 说明之后）：

```cpp
// QgsExpressionLineEdit is a real single-line editor with true validation
// (QgsExpression::checkExpression) and a non-blocking multi-line dialog.
// The other widgets in this file are still inert: they construct, they render
// nothing, and they answer every question with the neutral default. Reach for
// them one at a time, when a user-visible failure names one.
```

**提交**：`docs(gui): state which trimmed widgets are real and which are inert`

## 验收

- `ctest -R "Trimmed GUI widget stubs"` 通过，两个新节各断言了一次「非法表达式被拒绝」。
- 一个非法表达式从输入框录入时：`isValidExpression()` 返回 false，输入框带错误说明的工具提示和浅红底色。
- 对话框用 `open()` 打开，OK 按钮在表达式非法时禁用。
- 全量 Tier 1 没有因为校验变真而出现未处理的失败。

## 延后项（写下来，本计划不做）

- **`QgsLayoutHtmlWidget`**：`setMasterLayout` 为空、属性槽全空（`antigravity_codeeditor_stubs.cpp:605-652`）。
  用户在布局里配置的 HTML 属性会被丢弃。等有用户可见故障报告时按同样方式做成真控件，或恢复上游实现并裁剪依赖。
- **`QgsAttributesFormProperties`**（`:255-280`）：全空，属同一个决定（路线图 D3）。
- **`QgsCodeEditor` 系列**：基类是裸 `QAbstractScrollArea`，不渲染、吞按键。替换它等于选 Qsci 还是自建编辑器，是 D3 的主体。
- **`src/stubs/Qsci`、`src/stubs/qwt`**：同上。
- **多行模式**：`setMultiLine()` 仍是空实现。有调用方需要时再接到对话框里的 `QPlainTextEdit`。

## 自查

- 覆盖：路线图 §9 的「表达式校验恒真」一行；D3 的范围边界在 Task 4 写进了源码注释。
- 占位符：`<view>` 是执行时才存在的值。
- 类型一致：`expression()` 返回 `QString`；`isValidExpression( QString * ) const` 与类声明一致；
  `expressionEdited` 有重载，所以 `textChanged` 用 lambda 连接而不是成员函数指针。
- 没有验证过的部分：代码没有编译过。两处 API 已对着源码核对：
  `QgsExpression::checkExpression` 的第三个参数是引用 `QString &errorMessage`
  （`src/core/expression/qgsexpression.h:471`，不是指针，也没有默认值，所以每个调用点都先声明一个 `QString`）；
  `isExpressionValid` 的形参名是 `expressionStr`，`updateLineEditStyle` 的默认实参只出现在声明里
  （`src/gui/qgsexpressionlineedit.h:169`、`:182`）。
