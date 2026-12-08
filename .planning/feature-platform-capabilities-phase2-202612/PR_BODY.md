# PR_BODY — feature-platform-capabilities-phase2-202612

(骨架;Phase 9 定稿后作为 `gh pr create --body-file` 内容)

## 未完成工作包

(节必须存在;Phase 9 填写,可为空)

## 摘要

(五个工作包完成后逐包摘要 + 验证命令/退出码表)

## 与开放 PR 的重叠声明

- #2265(未合入)改写 `src/geospatial/cog/cog_remote.{h,cpp}` 与 `stac_browser_dialog.cpp` 两处函数体;本 track 对这些文件只做追加式批量入口,不触碰其改动区域;rebase/merge 时如遇冲突按 `.agents/skills/resolving-merge-conflicts/SKILL.md` 收敛。
- #2262(未合入)在 `recipe_catalog.cpp` 修 instantiateRecipe 输出布线(≈:789);本 track 只动 prompts 投影函数(promptSummaries 及新增投影),不相交。
- `resources/translations/sicnu_zh_CN.ts` 与 #2262 均为追加 hunk;本 track 手工追加,未运行 lupdate 全量再生。

## Review

(Phase 7/8 后粘贴 REVIEW_LOG 结论:P0/P1=0;P2/P3 fixed or justified 明细)
