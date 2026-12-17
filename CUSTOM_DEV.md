# AyuGramDesktop Custom 自用维护与开发规范

本仓库（`fork`: `CiuFu/AyuGramDesktop`）是基于官方上游 `AyuGram/AyuGramDesktop`（`origin/dev`）维护的个人自用定制分支，用于在不丢失登录状态、可持续同步上游的前提下长期构建 Windows x64 正式版客户端。

---

## 1. 当前定制功能清单

所有定制逻辑优先放在独立的 `Telegram/SourceFiles/ayu/features/` 模块中，仅在上游文件保留最小接入钩子，以降低后续合并上游的冲突成本。

| 功能模块 | 主要文件 | 说明 |
|---|---|---|
| **内联按钮翻译 & 气泡原地翻译** | `ayu/features/translator/inline_button_translator.*`<br>`ayu/features/translator/html_parser.*`<br>`ayu/features/translator/ayu_translator.cpp`<br>`ayu/features/translator/ayu_translate_provider.cpp`<br>`history/history_item.cpp`<br>`history/view/history_view_translate_tracker.*`<br>`history/view/history_view_context_menu.cpp`<br>`history/history_inner_widget.cpp` | 整聊翻译与单条消息右键「翻译消息」同步翻译内联键盘按钮；翻译后保留原消息中的链接、`@用户名` 与 `/命令` 实体；在 AyuGram 设置 → 常规提供开关。 |
| **群组/频道静默接收** | `ayu/features/silence/silenced_chats.*`<br>`ayu/ayu_settings.*`<br>`data/data_pts_waiter.cpp`<br>`api/api_updates.cpp`<br>`data/data_session.cpp`<br>`history/history.*`<br>`history/history_widget.*`<br>`ayu/ui/context_menu/context_menu.*`<br>`window/window_peer_menu.cpp`<br>`ayu/ui/settings/settings_chats.cpp` | 仅作用于普通群组与频道/超级群（不含私聊、Bot、收藏夹、频道私信）。开启「静默接收」后自动移入归档、冻结列表排序位置、屏蔽红点/通知/增量拉取与短轮询；聊天顶部显示提示横幅，Ayu 设置 → 聊天提供管理弹窗；点击「恢复接收」仅同步最新消息，不拉取积压历史、不自动已读。 |
| **清除本地历史记录** | `ayu/features/silence/silenced_chats.*`<br>`ayu/ui/context_menu/context_menu.*`<br>`window/window_peer_menu.cpp` | 补足公开群、话题群、非管理员频道右键与右上角菜单缺少官方「清除历史记录」的问题（已有官方清除的对话保持原样）。二次确认后仅清除本机内存消息、共享媒体索引、图片缓存及 AyuGram 本地已删记录，不碰服务器；静默对话恢复接收时自动清理空占位并拉取最新消息。 |
| **中文本地化回退** | `Telegram/Resources/langs/lang.strings`<br>`ayu/ayu_lang.cpp` | 为新增的 `ayu_*` 文案键提供英文默认项及简/繁中文内置回退（`ApplyBuiltinFallbacks`），在云端语言包未收录时自动显示中文。 |
| **Windows CI & 本地安全更新** | `.github/workflows/build-win.yml`<br>`scripts/update-local-win.ps1`<br>`Telegram/build/prepare/prepare.py` | GitHub Actions 自动构建 Windows x64 `Release`（默认）与 `Debug`（按需手动触发）；修复 `tdesktop_rust` Cargo 锁依赖；提供不触碰 `tdata\` 的本地一键更新脚本。 |

---

## 2. 分支管理规范

远端约定：
- `origin`：`https://github.com/AyuGram/AyuGramDesktop.git`（官方上游，只拉不推）
- `fork`：`https://github.com/CiuFu/AyuGramDesktop.git`（个人仓库，默认分支为 `custom`）

分支职责：

| 分支 | 定位 | 规则 |
|---|---|---|
| `dev` | 官方上游纯镜像 | 永远不在 `dev` 上直接提交定制代码，仅用于对齐 `origin/dev`。 |
| `custom` | **唯一长期自用主分支**（`fork` 默认分支） | 存放所有已验证的自用定制功能；推送自动触发 Windows `Release` 构建，并持久化全量依赖库缓存供所有分支继承。 |
| `feat/<name>` | 临时大功能开发分支 | 仅在开发较大、需多轮调试的功能时从 `custom` 切出；push 不会自动消耗 CI，需要调试时在 Actions 手动触发 `Debug` 构建；完成后合并回 `custom` 并删除临时分支。 |

### 同步上游标准流程

需要跟进官方 AyuGram / Telegram 新版本时，在 `custom` 分支执行：

```powershell
git checkout custom
git fetch origin
git merge origin/dev
```

- 推荐用 `merge` 而非 `rebase`，保留完整合并历史、避免强推。
- 若 `Telegram/build/prepare/prepare.py` 出现冲突且上游已修复 `tdesktop_rust` 锁依赖，优先采纳上游版本。
- 冲突解决后提交并推送 `git push fork custom`，CI 将按新基准自动编译；若 `prepare.py` / `qt_version.py` / SDK 版本有变，CI 会自动按新 `CACHE_KEY` 重建依赖缓存。

---

## 3. 版本管理规范

- **不修改 `Telegram/build/version` 内的 `AppVersion`**：始终跟随上游版本号（当前为 `7.5.1` / `7005001`），避免合并冲突，同时保证 `tdata\` 与官方版本始终向上兼容。
- **使用 Git Tag + GitHub Release 标识自用版本**：
  - 格式：`v<上游版本>-custom.<序号>`（例如 `v7.5.1-custom.1`、`v7.5.1-custom.2`）。
  - 合并上游升级到新版本（如 `7.6.0`）后，序号归 1：`v7.6.0-custom.1`。
- **发版方式**：
  - 方式一（推荐，零重复编译）：先推 `custom` 编译并实测通过，再用已验证的 `Release` 产物通过 `gh release create v7.5.1-custom.1 ...` 归档。
  - 方式二（自动发版）：确保 `custom` 默认分支缓存已就绪后，打 tag 并推送 `git push fork v7.5.1-custom.1`，CI 会自动编译 `Release` 并打包 zip 发布到 GitHub Releases。

---

## 4. 开发与提交规范

遵循仓库根目录 `AGENTS.md` 与 `REVIEW.md` 约定，并额外遵守以下定制守则：

### 代码组织与风格
- **最小改动原则**：优先复用 Telegram Desktop / AyuGram 既有组件与机制，不为未提出的需求加抽象或配置项。
- **隔离定制代码**：新功能放 `Telegram/SourceFiles/ayu/features/<feature>/` 并在 `Telegram/CMakeLists.txt` 的 `ayugram_files` 中注册；上游文件内新增 AyuGram 头文件统一放在 `// AyuGram includes` 区块（标记前 1 空行、区块后 2 空行）。
- **编码与格式**：Windows 文本文件统一 **CRLF** 换行、**UTF-8 无 BOM**；单行宽度 ≤ 78 列（tab 宽 4）；使用 `u"..."_q` 字面量；注释仅写「为什么」且每笔提交严格控制数量；禁止在文档或注释中引用行号。
- **中文回退安全**：`ayu/ayu_lang.cpp` 中的内置中文回退使用 `\uXXXX` Unicode 转义，避免 MSVC 编码页差异导致乱码。
- **本地不编译**：本机无 MSVC 工具链，提交前务必执行 `git diff --check`、CRLF/BOM 与列宽检查，并核对头文件与符号签名，再交由 GitHub Actions 编译验证。

### Commit 提交规范
- 使用 Conventional Commits 单行简洁英文主题（约 50–60 字符），类型前缀：
  - `feat:` 新功能
  - `fix:` Bug 修复
  - `ci:` GitHub Actions 与构建流程改动
  - `build:` 依赖与构建脚本改动
  - `docs:` 文档更新
  - `refactor:` 仅结构调整、无行为变化
- 不添加 `Co-Authored-By:` 或工具署名尾部。
- 按独立关注点拆分提交（功能、CI、文档分开），便于日后排查或回滚。

---

## 5. CI 构建与本地免重登更新

### CI 构建策略（`.github/workflows/build-win.yml`）
- **默认正式版**：推送到 `custom` 分支默认构建 `Release`（`/O2` 优化、关闭 LTO 防 16GB Runner 爆内存、禁用官方自动更新、剥离 `.pdb`），制品名 `AyuGram-win64-Release`（保留 14 天）。
- **按需 Debug**：大功能需要排查问题时，在 GitHub Actions 页面对目标分支手动点击 **Run workflow**，将 `build_type` 选为 `Debug`。
- **缓存机制**：`prepare-libs` 一次性准备 Debug + Release 全量依赖并缓存为 `Windows-x64-libs-full-<CACHE_KEY>`（挂在默认分支 `custom` 下，后续所有 `custom` 推送与新开 `feat/*` 分支均可直接命中）。
- **防重编保护**：全局 `concurrency` 设为 `build-win-win64` 且 `cancel-in-progress: true`，连续推送自动取消旧任务。

### 本地更新（永不丢登录态）
Windows 版 AyuGram 在可写目录下以**便携模式**运行，登录会话、Ayu 设置（`ayu_settings.json`）与消息库（`ayudata.db`）全部保存在 **`AyuGram.exe` 同级的 `tdata\` 目录**中：

1. 固定一个自用安装目录（例如 `D:\AyuGram\`），首次迁移前建议压缩备份一份 `tdata\`。
2. 每次 CI 编译完成后，**先彻底退出 AyuGram**，在仓库根目录运行安全更新脚本：
   ```powershell
   # 默认拉取最新成功的 Release 制品并安全更新
   .\scripts\update-local-win.ps1 -InstallDir "D:\AyuGram"

   # 或按已发布的 GitHub Release Tag 更新（支持随时回滚历史版本）
   .\scripts\update-local-win.ps1 -InstallDir "D:\AyuGram" -Tag "v7.5.1-custom.1"
   ```
3. 脚本会检查进程是否已关闭，校验新 `AyuGram.exe` 完整性，且**只覆盖 `AyuGram.exe` 与 `modules\`，绝不触碰 `tdata\`**。
4. 切勿将已由高版本号打开过的 `tdata\` 拿去给更低版本号的客户端读取（`ReadFile` 会拒绝高版本文件导致重置登录态）。
