# mio（中文）

**mio** 是一种编译型系统编程语言，使用 LLVM 和 LLD 将 `.mio` 源文件编译为原生可执行文件。它结合了熟悉的类 C 控制流、独特的类型书写风格、显式指针与引用、类、模板和编译期条件指令。

编译器和包管理器使用 C++ 实现。mio 希望在提供现代代码组织方式的同时，保留对原生代码的直接控制能力。

## 语言特点

- **原生编译：** 基于 LLVM 生成代码并链接为原生程序，运行时不需要虚拟机。
- **系统编程：** 支持定宽整数、指针、引用、数组、枚举、联合体和 C 互操作。
- **现代抽象：** 支持类、继承、虚函数、运算符重载、命名空间和模板。
- **独特语法：** 例如 `var count: i32 = 0`、`*char` 指针类型，以及用 `$...$` 定界的模板参数。
- **编译期配置：** 支持 `@macro`、`@if` 指令及编译器提供的平台和架构宏。
- **包生态：** 使用 Carico 管理 Mio 依赖，包也可以提供安装后可直接使用的命令行程序。

完整语法、教程、编译器选项、标准库文档和实现介绍请查看 [mio Wiki](https://github.com/mioLanguage/mio/wiki)。编译器相关指南也可参阅 [`mioc/README.md`](mioc/README.md)。

## 包注册表

Carico 默认使用 [Mio Package 包注册表](https://miolanguage.github.io/mp/)，注册表源码项目是 [`mioLanguage/mp`](https://github.com/mioLanguage/mp)。发布包时，可向 `mp` 项目添加包元数据并提交 pull request，等待审核。包管理器用法请参阅 [`carico/README.md`](carico/README.md)。

## 参与贡献

欢迎为编译器、标准库、包管理器和文档贡献代码。

1. 使用 [Issues](https://github.com/mioLanguage/mio/issues) 报告问题，或讨论较大的改动。
2. 提交范围清晰、说明充分的 pull request。
3. 尽可能构建并测试受影响的组件；行为变更请同步添加或更新测试。
4. 语言或编译器行为有变化时，请一并更新对应的 [Wiki 文档](https://github.com/mioLanguage/mio/wiki)。

仓库结构和贡献流程请参阅 Wiki 的[开发文档](https://github.com/mioLanguage/mio/wiki/Development)。

---

# mio(English)

**mio** is a compiled system programming language that turns `.mio` source files into native executables using LLVM and LLD. Its design combines familiar C-like control flow with a distinct type-first style, explicit pointers and references, classes, templates, and compile-time conditional directives.

The compiler and package manager are written in C++. The language aims to offer direct control over native code while providing modern abstractions for organizing larger programs.

## Language highlights

- **Native compilation:** LLVM-based code generation and native linking; no virtual machine is required at runtime.
- **Systems programming:** fixed-width integer types, pointers, references, arrays, enums, unions, and C interoperability.
- **Modern abstractions:** classes, inheritance, virtual methods, operator overloading, namespaces, and templates.
- **Distinctive syntax:** declarations such as `var count: i32 = 0`, pointer types such as `*char`, and `$...$` template parameters.
- **Compile-time configuration:** `@macro` and `@if` directives, plus compiler-provided platform and architecture macros.
- **Package ecosystem:** Carico manages Mio dependencies, and packages can provide installable command-line binaries.

For the full syntax, tutorials, compiler options, library documentation, and implementation details, visit the [mio Wiki](https://github.com/mioLanguage/mio/wiki). A compiler-focused guide is also available in [`mioc/README.md`](mioc/README.md).

## Package registry

Carico uses the [Mio Package registry](https://miolanguage.github.io/mp/) by default. The registry's source project is [`mioLanguage/mp`](https://github.com/mioLanguage/mp). To publish a package, add its package metadata to the `mp` project and submit a pull request for review. See [`carico/README.md`](carico/README.md) for package manager usage.

## Contributing

Contributions to the compiler, standard library, package manager, and documentation are welcome.

1. Open an [issue](https://github.com/mioLanguage/mio/issues) to report a bug or discuss a substantial change.
2. Submit a pull request with a focused change and a clear description.
3. Build and test the affected component where possible; include or update tests for behavior changes.
4. For language or compiler changes, update the relevant [Wiki documentation](https://github.com/mioLanguage/mio/wiki) as well.

See the Wiki's [development documentation](https://github.com/mioLanguage/mio/wiki/Development) for repository structure and contributor guidance.
