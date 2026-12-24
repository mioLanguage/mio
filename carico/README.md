# Carico 使用指南

Carico 是 Mio 的包管理器。它可以解析并安装依赖、为项目维护版本锁文件，也可以在安装包时编译包声明的命令行程序。

## 安装前准备

- 安装 `carico` 和 Mio 编译器 `mioc`。
- 编译包中的命令行程序时，Carico 会调用 `mioc`。请将 `mioc` 放在 `carico` 可执行文件旁边，或确保 `mioc` 可从 `PATH` 找到。
- 运行 `carico setup` 将 Carico 命令目录加入用户 `PATH` 或 shell 配置。Windows 会更新当前用户的 PATH 注册表项；Linux/macOS 会更新 shell 配置文件。

Linux/macOS 上，`carico setup` 根据 `$SHELL` 更新 Bash、Zsh 或 Fish 的配置文件；无法识别 shell 时更新 `~/.profile`。重复运行不会重复添加配置。Windows 上也可重复运行；新开的终端会继承 PATH 更新，已打开的终端需重新启动。

## 包清单

包根目录使用 `carico.toml` 描述包元数据、依赖和可执行目标：

```toml
[package]
name = "hello-tools"
version = "1.0.0"

[dependencies]
some-library = "^1.2.0"

[[bin]]
name = "hello"
path = "src/main.mio"

[[bin]]
name = "hello-check"
path = "src/check.mio"
```

`[[bin]]` 可以出现多次：

- `name` 是安装后使用的命令名。命令名会转换为小写，只允许 ASCII 字母、数字、点、下划线和连字符。
- `path` 是相对于包根目录的 `.mio` 源文件路径，不能使用绝对路径或 `..` 跳出包目录。
- 每个声明的源文件都会在安装时由 `mioc` 编译成独立程序。
- 未声明 `[[bin]]` 的包不会生成命令。

## 常用命令

```sh
# 安装指定包，不要求当前目录有项目
carico install some-package
carico install some-package@1.2.3

# 配置 Carico 命令目录
carico setup

# 将包添加到当前项目的 carico.toml，并安装
carico add some-package
carico add some-package@^1.2.0

# 安装当前项目 carico.toml 中声明的依赖
carico install

# 为当前项目解析依赖、生成/更新 carico.lock、安装依赖并编译项目
carico build src/main.mio

# 同 build，然后运行生成的程序
carico run src/main.mio

# 移除项目依赖
carico remove some-package

# 查看或设置 registry 镜像
carico mirror
carico mirror https://example.com/registry/
```

`build` 和 `run` 必须在包含 `carico.toml` 的项目目录中执行。它们会优先使用与清单依赖匹配的 `carico.lock`；锁文件缺失或不匹配时会重新解析并写入锁文件。`carico.lock` 位于项目根目录，不放在全局包安装目录中。

`install <包名>` 可以在任意目录单独安装包，不会修改项目清单或项目锁文件。`install`（不带包名）安装当前项目清单中的依赖；如果没有项目清单，则没有项目依赖可安装。

## 命令名冲突与强制覆盖

如果另一个包已经提供相同命令名，安装会失败并提示冲突。检查目标命令后，可通过 `--force` 明确覆盖：

```sh
carico install some-package --force
carico add some-package --force
carico build --force src/main.mio
carico run --force src/main.mio
```

强制覆盖会替换 `~/.carico/bin`（Windows 为 `%USERPROFILE%\.carico\bin`）中的同名程序，并更新 `~/.carico/packages.json` 中记录的命令归属。`--force` 只影响二进制命令冲突，不会改变版本约束规则。

## 子包

安装时可以选择启用包中声明的子包：

```sh
carico install some-package --enable optional-module
carico install some-package --enableall
```

## 注册表镜像

`CARICO_REGISTRY` 环境变量优先于 Carico 配置文件中的镜像地址；未设置时使用默认 registry。也可以使用 `carico mirror <url>` 保存镜像地址。

# Carico Guide

Carico is the package manager for Mio. It resolves and installs dependencies, maintains a project lockfile, and can compile command-line programs declared by packages during installation.

## Prerequisites

- Install `carico` and the Mio compiler, `mioc`.
- Carico invokes `mioc` when compiling package binaries. Put `mioc` beside the `carico` executable or make it available on `PATH`.
- Run `carico setup` to add Carico's command directory to your user `PATH` or shell configuration. Windows updates the current user's PATH registry value; Linux/macOS updates the shell configuration.

On Linux/macOS, `carico setup` updates the Bash, Zsh, or Fish configuration selected by `$SHELL`; if the shell is not recognized, it updates `~/.profile`. Repeated runs do not duplicate the entry. On Windows, repeated runs are also safe; new terminals inherit the PATH change, but already-open terminals must be restarted.

## Package manifest

Use `carico.toml` at the package root to describe package metadata, dependencies, and executable targets:

```toml
[package]
name = "hello-tools"
version = "1.0.0"

[dependencies]
some-library = "^1.2.0"

[[bin]]
name = "hello"
path = "src/main.mio"

[[bin]]
name = "hello-check"
path = "src/check.mio"
```

You can declare multiple `[[bin]]` targets:

- `name` is the command users run after installation. Names are converted to lowercase and may contain only ASCII letters, digits, periods, underscores, and hyphens.
- `path` is the `.mio` source path relative to the package root. Absolute paths and paths containing `..` are rejected.
- Each declared source file is compiled into a separate program by `mioc` during installation.
- Packages without `[[bin]]` declarations do not install commands.

## Common commands

```sh
# Install a package without requiring a project in the current directory
carico install some-package
carico install some-package@1.2.3

# Configure Carico's command directory
carico setup

# Add a dependency to the current project's carico.toml and install it
carico add some-package
carico add some-package@^1.2.0

# Install dependencies declared in the current project's carico.toml
carico install

# Resolve dependencies, create/update carico.lock, install dependencies, and compile
carico build src/main.mio

# Build as above, then run the generated program
carico run src/main.mio

# Remove a project dependency
carico remove some-package

# Show or set the registry mirror
carico mirror
carico mirror https://example.com/registry/
```

Run `build` and `run` from a project directory containing `carico.toml`. They reuse `carico.lock` when its recorded manifest dependencies match; if the lockfile is missing or out of date, Carico resolves dependencies again and writes a new lockfile. `carico.lock` belongs in the project root, not in the global package installation directory.

`install <package>` can install a package from any directory and does not modify a project manifest or project lockfile. Bare `install` installs dependencies from the current project's manifest. If there is no project manifest, there are no project dependencies to install.

## Command conflicts and force override

Installation fails if another package already provides the same command name. Review the command you intend to replace, then use `--force` to explicitly override it:

```sh
carico install some-package --force
carico add some-package --force
carico build --force src/main.mio
carico run --force src/main.mio
```

Force override replaces the same-named program in `~/.carico/bin` (or `%USERPROFILE%\.carico\bin` on Windows) and updates command ownership in `~/.carico/packages.json`. `--force` only affects binary command conflicts; it does not change version constraint rules.

## Subpackages

Select subpackages to enable during installation:

```sh
carico install some-package --enable optional-module
carico install some-package --enableall
```

## Registry mirror

The `CARICO_REGISTRY` environment variable takes precedence over the mirror saved in Carico's configuration. If neither is set, Carico uses its default registry. You can also save a mirror with `carico mirror <url>`.
