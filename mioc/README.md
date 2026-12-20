# mioc 编译器与 Mio 语言速览

本文档介绍如何构建和调用 `mioc`，并列出经当前编译器实现核对过的基础语法示例。完整语法、教程和标准库说明请参阅 [mio Wiki](https://github.com/mioLanguage/mio/wiki)。

This document covers building and invoking `mioc`, with a short syntax guide checked against the current compiler. See the [mio Wiki](https://github.com/mioLanguage/mio/wiki) for the full language reference, tutorials, and standard library documentation.

## 构建

从 [Releases](https://github.com/mioLanguage/mio/releases) 获取预编译版本，或在仓库根目录运行构建脚本。

构建需要 C++17 编译器，以及带开发头文件和 LLD 的 LLVM。Linux/macOS 脚本会读取 `LLVM_DIR`，或查找常见的 LLVM 安装目录；如自动查找失败，请显式设置该变量。构建脚本也会链接 zlib 和 zstd。

Linux/macOS：

```sh
bash mioc/build.sh
```

Windows PowerShell：

```powershell
.\mioc\build.ps1
```

Windows 环境可能需要通过 `LLVM_DIR` 指向包含 LLVM/LLD 开发文件的安装目录。构建产物写入仓库根目录的 `bin/mioc`（Windows 为 `bin/mioc.exe`）。

## 命令行

```sh
mioc <input...> [options]
```

输入可以是 `.mio` 源文件、`.ll` LLVM IR、`.s` 汇编或 `.o` 目标文件；链接库也可作为输入（Windows 使用 `.lib`，Linux/macOS 使用 `.a`）。

| 选项 | 说明 |
|---|---|
| `-o <file>` | 指定输出文件 |
| `-S` | 将单个 `.mio` 输入编译为汇编文件 |
| `-c` | 将单个 `.mio` 输入编译为目标文件，不链接 |
| `-I <path>` | 添加 Mio 文件搜索路径 |
| `-D <name>[=<integer>]` | 定义预处理宏；省略值时为 `1` |
| `--extern <name>=<path>` | 为 `import [name]` 提供已解包的包目录 |
| `-l <lib>` / `-l<lib>` | 链接指定库 |
| `-O0` … `-O3` | 设置优化级别 |
| `--release` | 使用发布模式（`-O2` 并启用目标文件缓存） |
| `-static` | 请求静态链接 |
| `-v` / `--version` | 显示版本信息和帮助 |
| `-h` / `--help` | 显示帮助 |

单个 Mio 源文件默认生成同名 `.exe` 文件（例如 `hello.mio` 生成 `hello.exe`）；多输入编译默认生成 `a.exe`。`.exe` 是输出文件名后缀，实际可执行文件格式取决于构建平台。

```sh
mioc hello.mio
mioc hello.mio -o hello.exe
mioc hello.mio -S
mioc hello.mio -c
mioc hello.mio -I ./include -D DEBUG
mioc hello.mio --release
```

编译包代码时，可通过 `--extern` 映射包名到其安装目录。Carico 的 `build` 和 `run` 会自动传入这些映射：

```sh
mioc main.mio --extern utils=/path/to/packages/utils-1.0.0
```

标准库搜索路径会从 `mioc` 可执行文件旁边的 `include/` 或上一级 `include/` 自动查找；项目自有 Mio 文件目录可用 `-I` 添加。

## Hello Mio

```mio
import "stdio";

i32 main() {
    printf("Hello, Mio!\n");
    return 0;
}
```

```sh
mioc hello.mio
./hello.exe
```

## 语法速览

### 注释、导入与预处理

`#` 从当前位置注释到行尾。用带引号的路径导入 Mio 文件；导入位置必须在文件顶层。

```mio
import "stdio";
import "local.mio";
```

条件编译指令为 `@if`、`@elif`、`@else` 和 `@end`。宏可由 `-D` 参数或源文件中的 `@macro` 定义：

```mio
@macro DEBUG
@if DEBUG
    printf("debug build\n");
@else
    printf("normal build\n");
@end
```

### 变量与类型

变量声明使用 `var`，常量声明使用 `const`。局部变量可以从部分初始化表达式（例如字面量）推导类型；函数调用结果、类构造结果和枚举变体等场景应显式写出类型。

```mio
var count: i32 = 42;
var inferred = 42;
const limit: i32 = 100;
var message: *char = "hello";
var letter: char = 'A';
```

内置类型包括 `i8`、`i16`、`i32`、`i64`、`i128`，对应的 `u8`、`u16`、`u32`、`u64`、`u128`，以及 `isize`、`usize`、`f32`、`f64`、`bool`、`char` 和 `void`。指针写作 `*T`，引用写作 `&T`，右值引用写作 `&&T`。

### 函数与控制流

函数参数写作 `名称: 类型`。函数体最后一个不带分号的表达式会作为隐式返回值；也可以显式使用 `return`。

```mio
i32 add(a: i32, b: i32) {
    a + b
}

i32 main() {
    var total: i32 = add(2, 3);
    if (total > 0) {
        return total;
    }
    return 0;
}
```

控制流包括 `if`/`else`、`while`、`for`、`break`、`continue` 和 `goto`。条件表达式需放在括号中。

### 类、枚举与联合体

类用 `class` 声明。类是值类型，赋值采用浅拷贝；构造表达式赋值时应显式标注变量类型。

```mio
class Point {
public:
    x: f64;
    y: f64;
    Point(x: f64, y: f64): x(x), y(y) {
    }
};

i32 main() {
    var point: Point = Point(1.0, 2.0);
    return 0;
}
```

类支持访问控制、构造/析构函数、单继承、虚函数和运算符重载。枚举成员使用裸名称，变量类型要显式声明：

```mio
enum Color {
    Red,
    Green,
    Blue
}

var selected: Color = Red;
```

`union` 的成员共享同一块内存；读取未激活成员可能产生未定义行为。

### 命名空间与模板

命名空间成员使用 `::` 访问。模板参数放在 `$...$` 中：

```mio
template$T:typename$
T max(a: T, b: T) {
    if (a > b) {
        return a;
    }
    return b;
}

i32 main() {
    var result: i32 = max(1, 2);
    return result;
}
```

更多语法细节、已知限制和标准库用法请查看 [语言参考](https://github.com/mioLanguage/mio/wiki/LanguageReference) 与 [教程](https://github.com/mioLanguage/mio/wiki/Tutorial)。
