# GitHub 团队使用说明

> 适用场景：充电网 T06 三人协作，三条功能分支并行开发，最终汇入 `main`。
> 下文用 `feat/core`、`feat/data`、`feat/ui` 举例；分支名以仓库实际为准。若默认主分支叫 `master`，把命令里的 `main` 换成 `master`。命令为 PowerShell 写法。

## 1. 先记住四件事

1. `git fetch origin` 只更新远端分支信息，不改当前分支，也不改工作区。
2. `git merge` 是把指定分支合入**当前所在分支**，所以合并前先确认自己在哪条分支。
3. 自己的分支通过 `git push` 推到 `origin/feat/core`；要进主分支，必须先把功能分支合并进 `main`，再推送 `main`。
4. 不要用 `git push --force` 解决冲突，也不要长期直接在 `main` 上写功能。

```text
feat/core ─┐
feat/data ─┼─→ main ─→ origin/main
feat/ui   ─┘
```

## 2. 第一次使用：克隆并确认身份

```powershell
git clone <仓库地址>
cd <仓库目录>

# 仅在第一次设置时执行
git config --global user.name "你的名字"
git config --global user.email "你的邮箱"

git remote -v
```

`git remote -v` 应能看到 `origin`。如果远端名不是 `origin`，下面所有 `origin` 都换成实际远端名。

## 3. 拉取并创建自己的分支

每次开始新任务前，先让本地 `main` 跟上远端：

```powershell
git switch main
git pull --ff-only
```

创建并首次推送自己的分支：

```powershell
git switch -c feat/core
git push -u origin feat/core
```

- `git switch -c feat/core`：创建并切换到新分支。
- `git push -u origin feat/core`：把分支推到 GitHub，并设置上游关联；以后执行 `git push` 即可。
- 如果分支已经存在，用 `git switch feat/core`，不要再加 `-c`。
- 其他人的分支分别是 `feat/data`、`feat/ui`。

## 4. 日常开发：提交并推送自己的分支

```powershell
git switch feat/core
git pull --ff-only
git status

git diff
git add src/core tests/core
git commit -m "feat(core): 完成含缓冲的冲突检测"
git push
```

只添加自己负责的目录，提交说明写清楚做了什么。每天收工前至少把自己的有效改动推送到 `origin/feat/core`。

切换分支前先看 `git status`：有未提交修改时，先提交，避免把工作带到错误的分支。

## 5. 把主分支的新改动同步到自己的分支

如果别人已经把代码合进 `main`，你的分支需要跟上：

```powershell
git fetch origin
git switch feat/core
git merge origin/main
```

**必须先切到自己的分支再合并。** 因为 `git merge origin/main` 是把最新主分支合入当前分支。如果你当前在 `main`，它只会更新 `main`，并不会更新 `feat/core`。

如果出现冲突：

```powershell
git status
# 打开冲突文件，解决冲突标记
git add <解决后的文件>
git commit
git push
```

解决冲突后要重新构建、运行测试，再推送。

## 6. 把自己的分支合并进主分支

先确认 `feat/core` 已经同步过最新 `origin/main`、测试通过并推送到远端：

```powershell
git switch feat/core
git push
```

### 6.1 本地快进合并（允许直接推送 main 时）

```powershell
git switch main
git pull --ff-only
git merge --ff-only feat/core
git push origin main
```

这四步依次是：更新本地主分支 → 把功能分支合入主分支 → 推送主分支。

### 6.2 GitHub Pull Request（main 有分支保护时）

1. 把功能分支 `git push` 到 GitHub。
2. 打开仓库 → **Pull requests** → **New pull request**。
3. `base` 选 `main`，`compare` 选 `feat/core`。
4. 检查通过后点 **Merge pull request**。
5. 本地更新主分支：

```powershell
git switch main
git pull --ff-only
```

如果 `main` 被保护，`git push origin main` 会被拒绝，此时使用 PR 是正常流程，不是错误。

### 6.3 `--ff-only` 合并失败时

通常是因为合并前 `main` 又有了新提交，你的功能分支还没同步。不要强制推送，按下面顺序处理：

```powershell
git switch feat/core
git fetch origin
git merge origin/main

# 解决冲突，构建并测试
git push

git switch main
git pull --ff-only
git merge --ff-only feat/core
git push origin main
```

## 7. 三条分支如何依次并进主分支

每天约定一个整合负责人，按顺序合并，不要几个人同时推送 `main`。例如：

1. `feat/core` → `main`
2. `feat/data` → `main`
3. `feat/ui` → `main`

第一条分支合入主分支后，下一条分支先同步刚合进来的改动。以 `feat/data` 为例：

```powershell
git fetch origin
git switch feat/data
git merge origin/main
# 构建并测试后推送
git push

git switch main
git pull --ff-only
git merge --ff-only feat/data
git push origin main
```

`feat/ui` 同样先 `git merge origin/main`，测试和推送后再合入 `main`。

合并顺序可以根据当天依赖调整，但原则不变：**每次合并前，先把最新 `origin/main` 合入自己的分支并重新测试；一次只合一条。**

## 8. `--ff-only` 是什么意思

`--ff-only` 是 **fast-forward only**：只允许快进，不允许产生额外的合并提交。

```text
main:       A ─ B
                 \
feat/core:         C ─ D
```

此时 `main` 是 `feat/core` 的祖先，可以快进；合并后 `main` 直接指向 `D`。

```text
main:       A ─ B ─ E
                 \
feat/core:         C ─ D
```

此时两边都有新提交，无法快进。`git merge --ff-only feat/core` 会失败，提醒你先在自己的分支上合并 `origin/main` 并重新验证。

- `git pull --ff-only`：只允许把当前分支快进到它对应的远端分支；本地与远端分叉就失败，不会悄悄生成合并提交。
- `git merge --ff-only feat/core`：只有当前 `main` 可以直接前进到 `feat/core` 时才合并。

## 9. 常用命令速查

| 命令 | 作用 |
|---|---|
| `git status` | 查看当前分支和文件状态 |
| `git branch -vv` | 查看本地分支及其远端关联 |
| `git log --oneline --graph --decorate --all` | 查看分叉和合并历史 |
| `git switch main` | 切换到主分支 |
| `git switch feat/core` | 切换到自己的分支 |
| `git switch -c feat/core` | 新建并切换分支 |
| `git fetch origin` | 更新 `origin/*` 的远端信息，不合并 |
| `git pull --ff-only` | 拉取当前分支并只允许快进 |
| `git merge origin/main` | 把最新主分支合入当前分支 |
| `git add <文件或目录>` | 暂存改动 |
| `git commit -m "说明"` | 提交暂存改动 |
| `git push` | 推送到当前分支的远端 |
| `git push -u origin feat/core` | 首次推送并建立关联 |

## 10. 每次提交前的检查

- [ ] 我当前在自己的功能分支，不在 `main` 上直接开发。
- [ ] 开工前已拉取自己的分支；需要时已合入最新 `origin/main`。
- [ ] `git diff` 中没有密码、连接串等凭据，也没有 `build/` 等临时文件。
- [ ] 只提交自己负责的路径，提交说明清楚。
- [ ] 合并进 `main` 前已构建并运行相关测试。
- [ ] 出现冲突先解决、再测试，最后才提交推送。
- [ ] 没有使用 `git push --force` 覆盖别人的提交。

## 11. 常见误区

- `git fetch origin` 不会自动合并代码，合并还要执行 `git merge origin/main`。
- 在自己的分支执行 `git pull --ff-only`，拉的是 `origin/feat/core`，不是最新 `origin/main`。要获取主分支改动，用 `git merge origin/main`。
- 想让 `main` 拿到功能分支，不是执行 `git push origin feat/core:main`，而是先合并进本地 `main`，再 `git push origin main`。
- `git merge` 的合并目标永远是当前分支；执行前先用 `git branch --show-current` 或 `git status` 确认。
- 两条分支冲突时不要互相猜测删除代码；由相关模块负责人确认后在功能分支解决，并保存能复现问题的测试。
