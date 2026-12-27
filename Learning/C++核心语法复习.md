# C++ 核心语法复习笔记

> 写给“学过一点、现在几乎忘光”的你。不追求把 C++ 讲全，只保留最常用、最重要的核心：**看得懂常见代码，能自己写小程序**。
>
> 约定：示例按 **C++17** 编写；`//` 后面是解释。把示例敲进编译器里运行一遍，比只读一遍有用得多。

**目录**

- 第 0 章 怎么用这份笔记
- 第 1 章 第一个程序：读懂 C++ 的样子
- 第 2 章 变量、类型与常量
- 第 3 章 运算符
- 第 4 章 输入与输出
- 第 5 章 流程控制
- 第 6 章 `std::string` 与 `std::vector`
- 第 7 章 引用与指针
- 第 8 章 函数
- 第 9 章 struct 与 class
- 第 10 章 继承与多态
- 第 11 章 模板初步
- 第 12 章 现代 C++ 的常用工具
- 第 13 章 常见错误清单
- 第 14 章 学习路线与练习
- 附录 易混符号速查

---

## 0. 怎么用这份笔记

1. **每次学 1～2 章**，把示例敲进编译器运行，再试着改一改。只看不写，很快又会忘。
2. 每章先看“格式”和“一句话”，再看示例代码；代码里的注释说明关键行。
3. 学完一章，尝试不看资料重写一个最小例子。**能自己写出来，才算学会。**
4. 暂时不用钻研：模板元编程、多继承、移动语义细节、宏技巧。先用起来，以后自然会懂。

**怎么区分示例**：带 `int main()` 的代码块是完整程序，可以复制编译；只出现几行的代码块是片段，用来解释一个用法，需要放进函数里或补上相应的 `#include` 才能运行。

### 编译运行

假设源文件叫 `main.cpp`（`.cpp` 是 C++ 源文件后缀）。在命令行：

```bash
g++ -std=c++17 main.cpp -o main
./main          # Linux / macOS
```

Windows PowerShell 下最后一行写成 `.\main.exe`。也可以直接在 IDE（如 Visual Studio、CLion、Qt Creator）里点“运行”。`-std=c++17` 表示使用 C++17 标准。

> 报错时先看**第一条错误**和它指出的行号，通常第一条改完，后面的错误也跟着消失。

---

## 1. 第一个程序：读懂 C++ 的样子

```cpp
#include <iostream>                   // ① 引入输入输出工具

int main() {                          // ② 程序从这里开始执行
    std::cout << "Hello, C++!\n";     // ③ 把文字输出到屏幕
    return 0;                         // ④ 告诉系统：正常结束
}
```

### 1.1 逐行看

| 代码 | 作用 |
|---|---|
| `#include <iostream>` | 把标准库的输入输出**声明**引入，`std::cout` 才能用。这是预处理器指令，**行尾不加分号**。 |
| `int main() { ... }` | **主函数**，程序入口。`int` 表示它返回一个整数。 |
| `std::cout << "Hello, C++!\n";` | 把右边的内容送到屏幕。`\n` 表示换行。 |
| `return 0;` | 从 `main` 返回 0，表示程序正常结束。 |
| `// ...` | 注释。`/* ... */` 可以写多行注释；编译器会忽略它们。 |

- `{ ... }` 是**代码块**，`;` 是**语句结束符**。C++ 不靠换行区分语句，所以漏掉分号是最常见的错误之一。
- C++ **区分大小写**：`main` 不等于 `Main`，`cout` 不等于 `Cout`。
- 输出可以连着写：`std::cout << "a" << " = " << 1 << '\n';` 会输出 `a = 1`。
- `main` 末尾的 `return 0;` 可以省略（编译器会替你返回 0），但初学建议写完整。

### 1.2 `std::`、命名空间和 `::`

C++ 标准库里的名字大多住在名为 `std` 的**命名空间**里。`std::cout` 读作“`std` 命名空间里的 `cout`”。`::` 叫**作用域解析运算符**，意思是“**在谁里面找这个名字**”。

```cpp
#include <iostream>

namespace mylib {              // 定义自己的命名空间
    int count = 1;
    void hello() {}
}

int main() {
    std::cout << mylib::count << '\n';   // 1
    mylib::hello();                      // 调用 mylib 里的 hello
    return 0;
}
```

**作用**：不同库可以有同名函数而不冲突（`A::sort` 和 `B::sort` 是两回事），就像不同“姓氏”的人可以同名。

`using namespace std;` 会把 `std` 里的名字全部“倒进”当前作用域，之后可以只写 `cout`、`vector`。小练习图省事可以这样做；正式代码建议保留 `std::` 前缀，避免名字冲突。

> **单冒号 `:` 不是作用域符号，也不是 `::` 的简写。** 它是多种语法各自使用的分隔符：
>
> - 继承：`class Circle : public Shape { };`
> - 构造函数初始化列表：`Point(int x) : x_(x) { }`
> - 范围 for：`for (int x : v)`
> - 访问标签：`public:`、`private:`
> - `case 1:`、`default:`
> - 三目运算符：`a > b ? a : b`
>
> 看到单冒号，要结合上下文判断；看到 `::` 就理解为“谁里面的东西”。

### 1.3 从源码到运行

`.cpp` 源文件 → 编译 → 可执行文件（`.exe` 或无扩展名）。

- **编译错误**：语法或类型写错了，程序还没跑就报错。通常是漏分号、变量没声明、类型不匹配。
- **运行时错误**：程序跑起来后才发生，例如除以 0、数组越界。
- 以 `#` 开头的行先由**预处理器**处理：`#include` 引入头文件；`#define` 是文本替换的宏。写常量用 `const` / `constexpr`，写常用的小函数用普通函数，**不要用宏定义函数**。

---

## 2. 变量、类型与常量

### 2.1 变量：有名字的盒子

格式：

```
类型 变量名 = 初始值;
```

```cpp
#include <iostream>
#include <string>

int main() {
    int age = 18;              // 整数
    double price = 9.9;        // 小数
    char grade = 'A';          // 单个字符：用单引号
    bool passed = true;        // 真 / 假
    std::string name = "Tom";  // 字符串：用双引号，需要 <string>

    age = 19;                  // 修改变量
    std::cout << age << ' ' << name << '\n';  // 19 Tom
    return 0;
}
```

- **类型**决定盒子里能放什么、能做什么运算、占多少空间。
- **变量必须先有值再使用**。`int x;` 没初始化，里面的值是不确定的，读它可能得到垃圾值——养成“定义时顺手初始化”的习惯。
- 变量命名：只能由字母、数字、下划线组成，不能以数字开头，不能是关键字；区分大小写。常用 `snake_case` 或 `camelCase`。
- `'A'` 是字符（单引号），`"A"` 是字符串（双引号），不能混用。

常用类型：

| 类型 | 用来存 | 字面量示例 |
|---|---|---|
| `int` | 整数 | `42`、`-7` |
| `double` | 小数 | `3.14`、`0.5` |
| `char` | 单个字符 | `'A'`、`'\n'` |
| `bool` | 真假 | `true`、`false` |
| `std::string` | 一串字符 | `"hello"` |

### 2.2 `auto`、`const`、`constexpr`

```cpp
auto n = 42;               // 编译器推断 n 是 int
auto pi = 3.14;            // double

const int maxUsers = 100;  // 只读：初始化后不能改
// maxUsers = 200;         // 编译错误

constexpr int size = 10;   // 编译期常量：编译时就能确定
```

- `auto`：让编译器**从初始值推导类型**。它仍然是静态类型，类型一旦确定不变；不是“弱类型”。类型名很长或一眼能看出来时用它，其余情况写清楚类型更好。
- `const`：常量，初始化后不能修改；定义时必须给值。
- `constexpr`：比 `const` 更强，要求值在编译期即可算出，常用于数组长度、模板参数。初学可以先用 `const`。
- 常量名习惯全大写或 `kConstant` 风格，但不是语言强制。

---

## 3. 运算符

### 3.1 常见运算符

| 类别 | 运算符 | 说明 |
|---|---|---|
| 算术 | `+ - * / %` | 加、减、乘、除、取余 |
| 比较 | `== != < > <= >=` | 结果是 `bool`（真/假） |
| 逻辑 | `&& \|\| !` | 与、或、非 |
| 赋值 | `=`、`+=`、`-=`、`*=`、`/=` | `a += 3` 等价于 `a = a + 3` |
| 自增自减 | `++`、`--` | 加 1、减 1 |

### 3.2 整数除法：最经典的坑

```cpp
#include <iostream>

int main() {
    int a = 7, b = 2;
    std::cout << a / b << '\n';        // 3  ← 两个 int 相除，小数部分被丢掉
    std::cout << a % b << '\n';        // 1  ← 余数
    std::cout << a / 2.0 << '\n';      // 3.5 ← 有一个是 double
    std::cout << static_cast<double>(a) / b << '\n'; // 3.5
    return 0;
}
```

- `a / b` 中两个数都是整数时，会做**整数除法**：`7 / 2 == 3`，不是 3.5。想要小数，至少让一个操作数是小数（`2.0`），或用 `static_cast<double>(a)` 明确转换。
- `%` 是取余，只用于整数：`7 % 2 == 1`。
- 优先级：`* / %` 高于 `+ -`；不确定就加括号。
- `++i` / `i--` 表示自增/自减 1。在 `for` 循环里写 `++i` 或 `i++` 效果相同；不要在同一个表达式里对同一个变量多次自增。

### 3.3 比较、赋值与逻辑

```cpp
int x = 5;

bool isPositive = x > 0;   // true
bool same = x == 5;        // true

if (x > 0) { /* */ }       // 比较：判断是否相等用 ==

int n = 0;
if (n != 0 && 10 / n > 2) { /* 不会进入 */ }
// && 左边为假时，右边不会执行（“短路”），所以这里不会除以 0
```

- **`=` 是赋值，`==` 是比较**。`if (x = 0)` 是合法 C++（把 0 赋给 x，条件为假），但几乎肯定不是你想要的意思。
- `&&`（并且）、`||`（或者）、`!`（取反）的结果是 `bool`。`&&` 和 `||` 有**短路**特性：左边已经能确定结果，右边就不算了。
- 比较表达式本身就是值，可以存进 `bool` 变量。

---

## 4. 输入与输出

```cpp
#include <iostream>
#include <string>

int main() {
    std::string name;
    int age = 0;

    std::cout << "Enter name and age: ";
    std::cin >> name >> age;          // 从键盘读入

    std::cout << "Hi, " << name
              << ". You are " << age << " years old.\n";
    return 0;
}
```

输入 `Tom 18`，输出：

```
Hi, Tom. You are 18 years old.
```

- `std::cin >> 变量`：**从 cin 流向变量**（读入）；`std::cout << 值`：**从值流向 cout**（输出）。把箭头方向记成“数据流动的方向”就不容易混。
- `>>` 会跳过前面的空白（空格、换行），`std::string` 只读一个词，遇到空格就停。
- 想读一整行（包括空格），用 `std::getline`：

```cpp
std::string line;
std::getline(std::cin, line);          // 读一整行
```

如果前面刚用 `>>` 读过数字，换行符还留在输入缓冲区里，直接 `getline` 会读到空串。可以写成：

```cpp
std::getline(std::cin >> std::ws, line);   // 先跳过残留空白，再读一整行
```

- 换行：`'\n'` 是换行字符，通常比 `std::endl` 好（`endl` 还会额外刷新缓冲区）。初学统一写 `'\n'`。
- 输出错误信息可用 `std::cerr`，用法和 `std::cout` 一样。

---

## 5. 流程控制

### 5.1 `if / else`：根据条件走分支

```cpp
int score = 76;

if (score >= 60) {
    std::cout << "pass\n";
} else if (score >= 40) {
    std::cout << "retake\n";
} else {
    std::cout << "fail\n";
}
```

- 格式：`if (条件) { ... } else if (条件) { ... } else { ... }`
- 条件写在圆括号里，结果按 `bool` 判断；从上往下检查，**第一个为真的分支**执行后，后面的分支都跳过。
- 即使分支里只有一条语句，也建议保留花括号，减少以后修改时出错。

### 5.2 `while` 与 `do...while`：条件循环

```cpp
int i = 0;
while (i < 3) {
    std::cout << i << ' ';
    ++i;                       // 千万别漏：否则死循环
}
// 输出：0 1 2
```

`do...while` 先执行一次，再判断条件：

```cpp
int n = 0;
do {
    std::cout << "once\n";
    ++n;
} while (n < 0);               // 只输出一次：至少执行一次
```

### 5.3 `for`：计数循环

```cpp
for (int i = 0; i < 5; ++i) {
    std::cout << i << ' ';
}
// 输出：0 1 2 3 4
```

格式：

```
for (初始化; 条件; 更新) {
    循环体
}
```

执行顺序：**初始化一次 → 判断条件 → 执行循环体 → 执行更新 → 再判断条件**，如此反复，直到条件为假。`int i` 的作用域只在循环内部。

### 5.4 `break` 与 `continue`

```cpp
for (int i = 0; i < 10; ++i) {
    if (i == 3) continue;      // 跳过本次，进入下一轮
    if (i == 6) break;         // 立刻结束整个循环
    std::cout << i << ' ';
}
// 输出：0 1 2 4 5
```

### 5.5 `switch`：多分支相等判断

```cpp
int day = 2;
switch (day) {
    case 1:  std::cout << "Mon"; break;
    case 2:  std::cout << "Tue"; break;
    default: std::cout << "Other"; break;
}
```

- 适合“一个整数/enum 等于几，就做哪件事”。`default` 处理其余情况。
- **每个 `case` 结尾通常要写 `break`**，否则会继续执行下一个 `case`（穿透）。
- `switch` 的条件不能是 `std::string` 等类类型。初学阶段用 `if` 能解决绝大多数问题。

## 6. `std::string` 与 `std::vector`

这两个是 C++ 中最常用的“装东西的容器”。**会用它们，就可以告别 C 风格的字符数组和手写数组长度了。**

### 6.1 `std::string`：字符串

```cpp
#include <iostream>
#include <string>

int main() {
    std::string name = "Tom";
    name += " Lee";                      // 拼接，相当于 name = name + " Lee"
    std::cout << name << '\n';           // Tom Lee
    std::cout << name.size() << '\n';    // 7：字符个数
    std::cout << name[0] << '\n';        // T：下标从 0 开始

    name[0] = 't';                       // 修改第一个字符
    std::cout << name << '\n';           // tom Lee

    if (name == "tom Lee") {             // 字符串可以直接用 == 比较
        std::cout << "same\n";
    }
    return 0;
}
```

- 需要 `#include <string>`。
- `size()` 返回字符个数；`name[0]` 取第一个字符，最后一个字符是 `name[name.size() - 1]`。
- 用下标时一定要保证下标“不越界”；`[]` 不会自动检查范围。
- `+` / `+=` 可以拼接；`==` 可以比较内容。`name.empty()` 判断是否为空串。
- 含空格的整行字符串要用 `std::getline` 读入（见第 4 章）。

### 6.2 `std::vector`：可以变长的数组

```cpp
#include <iostream>
#include <vector>
#include <algorithm>                     // 为了用 std::sort

int main() {
    std::vector<int> nums = {3, 1, 4, 1, 5};   // 5 个 int
    nums.push_back(9);                          // 在末尾添加 9

    std::cout << nums.size() << '\n';           // 6
    std::cout << nums[2] << '\n';               // 4（下标从 0 开始）
    nums[2] = 10;                               // 修改下标为 2 的元素

    for (int x : nums) {                        // 范围 for：依次取出每个元素
        std::cout << x << ' ';
    }
    std::cout << '\n';                          // 3 1 10 1 5 9

    std::sort(nums.begin(), nums.end());        // 默认从小到大排序
    for (int x : nums) {
        std::cout << x << ' ';
    }
    std::cout << '\n';                          // 1 1 3 5 9 10
    return 0;
}
```

- `std::vector<int>` 读作“装着 int 的向量”。需要 `#include <vector>`。
- 常用操作：

| 写法 | 作用 |
|---|---|
| `std::vector<int> v;` | 定义空 vector |
| `std::vector<int> v = {1, 2, 3};` | 用一组初值创建 |
| `std::vector<int> v(5, 0);` | 创建 5 个元素，每个都是 0 |
| `v.push_back(x);` | 在末尾添加元素 |
| `v.size()` | 当前元素个数 |
| `v[i]` | 访问下标为 `i` 的元素（不检查越界） |
| `v.pop_back();` | 删除最后一个元素 |
| `v.empty()` | 是否为空 |

- **范围 for**：`for (int x : v)` 表示“把 `v` 里的每个元素依次拷贝给 `x`”。此时改 `x` 不会改到 `v`（只是拿到一份拷贝）。
- `std::sort(v.begin(), v.end())` 是排序的固定写法，需要 `#include <algorithm>`。`begin()`、`end()` 表示容器开头和结尾的位置，后面学迭代器会细讲。
- 越界访问 `v[100]` 后果不可预测（可能不报错，但程序行为异常）。用范围 for 遍历能避免多数下标错误；`v.at(i)` 会检查下标，越界时抛异常。

> 本章先记住只读的 `for (int x : v)`。想**修改**容器里的每个元素，要写成 `for (int& x : v)`——下一章的引用就是关键。

---

## 7. 引用与指针

这是 C++ 最重要也最容易混淆的一块。先抓住一句话：

> **引用是别名；指针是存地址的变量。**

### 7.1 引用 `&`：给变量起别名

```cpp
#include <iostream>

int main() {
    int a = 10;
    int& r = a;          // r 是 a 的别名（引用必须在这里绑定）

    r = 20;              // 通过别名改，a 也变成 20
    std::cout << a << '\n';   // 20

    // int& bad;         // 错误：引用必须初始化
    // int b = 1;
    // r = b;            // 注意：这不是让 r 改指 b，而是把 b 的值赋给 a
    return 0;
}
```

- 语法：`类型& 引用名 = 已存在的变量;`
- 引用**必须初始化**，而且一旦绑定就**不能改成指向别的变量**；`r = b` 是赋值，不是改绑。
- 引用没有“空引用”，它总是某个对象的别名。
- 最主要用途：函数参数（修改调用方的变量、避免拷贝）、范围 for 修改元素。

```cpp
std::vector<int> nums = {1, 2, 3};
for (int& x : nums) {     // x 是每个元素的引用
    x *= 2;               // 真的修改了 nums 里的元素
}
// nums 现在是 {2, 4, 6}
```

### 7.2 指针 `*`：保存地址的变量

```cpp
#include <iostream>

int main() {
    int a = 10;
    int* p = &a;             // &a 是 a 的地址，p 保存这个地址

    std::cout << *p << '\n'; // 10：*p 取出 p 指向的值（解引用）
    *p = 20;                 // 通过指针修改 a
    std::cout << a << '\n';  // 20

    p = nullptr;             // 不指向任何对象：空指针
    // std::cout << *p;      // 错：不能解引用空指针
    return 0;
}
```

- 语法：`类型* 指针名 = &变量;`，读作“指向 `类型` 的指针”。
- `&变量`：**取地址**；`*指针`：**解引用**，通过地址访问那个对象。
- `nullptr` 是空指针字面量。使用指针前先判断 `if (p != nullptr) { ... }`。
- 指针里保存的地址可以改变（`p = &other;`），指针也可以为空；这是它和引用的区别。
- 访问指针指向对象的成员时用 `p->member`，它等价于 `(*p).member`（第 9 章学了类以后会经常见到）。
- **初学建议**：需要修改调用方的变量、或避免拷贝大对象时用引用；变长数组用 `std::vector`，不要自己写 `new` / `delete`。指针先学会“读”：`&`、`*`、`->`、`nullptr`。

### 7.3 两个 `&` 和两个 `*`

同一个符号在不同位置意思不同，看它出现在哪儿：

| 写法 | 出现在哪里 | 含义 |
|---|---|---|
| `int& r = a;` | 类型部分 | 声明 `r` 是引用 |
| `&a` | 表达式里 | 取 `a` 的地址 |
| `int* p = &a;` | 类型部分 | 声明 `p` 是指针 |
| `*p` | 表达式里（不在声明中） | 解引用 |
| `a * b` | 两个数之间 | 乘法 |

看声明时，可以把 `int*` / `int&` 当成一个整体来读：“指向 int 的指针”“int 的引用”。

---

## 8. 函数

### 8.1 定义与调用

作用：把一段逻辑包起来，可以重复使用。格式：

```
返回类型 函数名(参数类型 参数名, ...) {
    函数体
    return 结果;      // 若返回类型是 void，则可以没有 return
}
```

```cpp
#include <iostream>
#include <string>

int add(int a, int b) {       // a、b 是形参，调用时会把实参的值复制过来
    return a + b;             // 结束函数，把结果交回调用处
}

void greet(const std::string& name) {   // void：不返回值
    std::cout << "Hi, " << name << '\n';
}

int main() {
    int sum = add(3, 4);      // 调用：实参 3、4
    std::cout << sum << '\n'; // 7
    greet("Tom");             // Hi, Tom
    return 0;
}
```

- 返回值类型写在最前面；`return` 会立即结束函数并返回一个值。
- `void` 表示不返回值。也可以提前 `return;` 退出 `void` 函数。
- 函数必须**先声明或定义**，然后才能调用。`int add(int a, int b);`（只有分号、没有函数体）叫函数声明；把函数定义放在 `main` 前面更省事。
- 函数名 + 参数类型（不看参数名）决定调用哪一个重载：

```cpp
int add(int a, int b) { return a + b; }
double add(double a, double b) { return a + b; }  // 同名，参数类型不同

add(1, 2);        // 调用 int 版
add(1.5, 2.5);    // 调用 double 版
```

- **默认参数**必须从参数列表的最右端开始给：`void print(int x, int times = 1);`，调用 `print(5)` 时 `times` 自动取 1。
- 函数的作用不仅是“复用”，还能把大问题拆小，给中间结果起名字。

### 8.2 参数传递：值 vs 引用

```cpp
#include <iostream>

void changeValue(int x) {    // 传值：函数拿到一个副本
    x = 100;
}

void changeRef(int& x) {     // 传引用：x 就是调用方那个变量
    x = 100;
}

int main() {
    int a = 1;
    changeValue(a);
    std::cout << a << '\n';  // 1：副本被改了，a 没变

    int b = 1;
    changeRef(b);
    std::cout << b << '\n';  // 100：改的是 b 本身
    return 0;
}
```

| 写法 | 含义 | 何时用 |
|---|---|---|
| `void f(int x)` | 传值：拿到副本，不会影响调用方的变量 | 小对象的只读参数 |
| `void f(int& x)` | 传引用：能修改调用方的变量 | 需要把修改带回去，如交换、累加 |
| `void f(const std::string& s)` | 传常量引用：不拷贝，也不能修改 | 只读地传 `string`、`vector` 等大对象 |

**重要习惯**：`std::string`、`std::vector` 这类大对象，如果只是想在函数里读，写 `const std::string& name`，避免整个对象被复制一遍。

```cpp
void print(const std::string& text) {    // 不拷贝，且保证不修改
    std::cout << text << '\n';
}
print("hello");    // 可以直接传字符串字面量
```

> 传参优先级：小对象按值；要修改用 `&`；只读大对象用 `const&`；很少需要传指针。

---

## 9. struct 与 class

### 9.1 `struct`：把相关数据打包

多个数据总是一起出现时，把它们组成一个新类型：

```cpp
#include <iostream>
#include <string>

struct Student {
    std::string name;
    int score = 0;
};

int main() {
    Student s;                 // 用 Student 类型创建对象 s
    s.name = "小明";            // 用 . 访问成员
    s.score = 90;
    std::cout << s.name << ' ' << s.score << '\n'; // 小明 90

    Student s2{"小红", 85};     // 也可以按成员顺序初始化
    std::cout << s2.score << '\n'; // 85
    return 0;
}
```

- `struct Student { ... };` **注意最后有分号**，它定义了一种新**类型**，不是变量。
- 变量 `s` 是 `Student` 类型的一个**对象**（也叫实例）。对象用 `.` 访问成员：`s.name`。
- 成员上的 `= 0` 是默认成员初始值：不显式赋值时，`score` 是 0。

### 9.2 `class`：数据 + 操作 + 访问控制

把“数据和操作这些数据的函数”放进同一个类型，就是**类**。

```cpp
#include <iostream>

class Counter {
private:                              // 私有：只有类里面的函数能访问
    int value_ = 0;

public:                               // 公有：外面可以调用
    void add(int n) {
        value_ += n;                  // 成员函数可以直接访问成员
    }

    int value() const {               // 只读成员函数
        return value_;
    }
};

int main() {
    Counter c;                        // 创建一个 Counter 对象
    c.add(3);                         // 用 . 调用成员函数
    c.add(4);
    std::cout << c.value() << '\n';   // 7

    // c.value_ = 100;                // 错误：value_ 是 private
    return 0;
}
```

- **类像图纸，对象是按图纸造出来的东西**。`Counter` 是类型，`c` 是一个具体的对象；可以创建很多个 `Counter` 对象，互不影响。
- `private` / `public` 是**访问权限**：`private` 成员只能在类的成员函数里访问，外部只能通过 `public` 提供的接口操作它。这叫**封装**：把内部细节藏起来，只暴露必要的操作。
- `int value() const` 里的 `const` 表示这个成员函数**承诺不修改对象**。只读的成员函数都应该加 `const`；`const Counter c;` 这样的常量对象只能调用 `const` 成员函数。
- `class` 和 `struct` 几乎一样：`class` 默认 `private`，`struct` 默认 `public`。习惯上，`struct` 用于简单的数据打包，`class` 用于有封装、有行为的类型。
- 成员变量名后面加 `_`（如 `value_`）只是常见习惯，用来区别参数和成员。

### 9.3 构造函数：对象出生时的初始化

构造函数在创建对象时自动调用，**名字和类相同，没有返回类型**。

```cpp
#include <iostream>
#include <string>

class Account {
private:
    std::string owner_;
    double balance_;

public:
    // 构造函数 + 成员初始化列表
    Account(const std::string& owner, double initial)
        : owner_(owner), balance_(initial) {
    }

    void deposit(double amount) {
        balance_ += amount;
    }

    double balance() const {
        return balance_;
    }
};

int main() {
    Account a("小明", 100.0);   // 自动调用构造函数
    a.deposit(50.0);
    std::cout << a.balance() << '\n';   // 150
    return 0;
}
```

- 冒号后面的 `owner_(owner), balance_(initial)` 是**成员初始化列表**：在进入函数体之前直接用参数初始化成员。这是 C++ 推荐的成员初始化方式。
- 调用 `Account a("小明", 100.0);` 时，`("小明", 100.0)` 对应构造函数的参数。
- 如果自己写了带参数的构造函数，编译器就不再自动提供无参构造函数；`Account a;` 会编译失败。
- **析构函数**写成 `~Account()`，在对象销毁时自动调用。现在不用急着自己写它：`std::string`、`std::vector` 会自己管理内存；需要手动管理的资源以后交给智能指针（第 12 章）。

### 9.4 再记两点

静态成员属于类本身，而不是某个对象：

```cpp
class Math {
public:
    static int square(int x) { return x * x; }
};

int n = Math::square(5);   // 用 类名:: 调用，不需要对象
```

- 成员函数里可以直接用成员名；有些代码写 `this->member`，`this` 表示“当前对象”。初学写 `member` 就行。
- 多个文件时，类通常写在头文件 `.h` 里，函数实现写在 `.cpp` 里；头文件开头写 `#pragma once` 防止被重复包含。初学阶段先在一个 `.cpp` 里写完整即可。

---

## 10. 继承与多态

**继承**解决“A 是一种 B”的关系；**多态**解决“用同一套代码统一地操作不同的对象”。

### 10.1 一个完整的例子

```cpp
#include <iostream>

class Shape {                              // 基类（父类）
public:
    virtual double area() const = 0;       // 纯虚函数：子类必须实现
    virtual ~Shape() = default;            // 虚析构函数
};

class Circle : public Shape {              // Circle 继承自 Shape
private:
    double radius_;

public:
    Circle(double r) : radius_(r) {}       // 调用基类默认构造函数，再初始化自己成员

    double area() const override {         // 重写基类的 area
        return 3.141592653589793 * radius_ * radius_;
    }
};

class Rectangle : public Shape {
private:
    double width_, height_;

public:
    Rectangle(double w, double h) : width_(w), height_(h) {}

    double area() const override {
        return width_ * height_;
    }
};

void printArea(const Shape& shape) {       // 用基类的引用接收任意形状
    std::cout << shape.area() << '\n';     // 运行时决定调用哪个 area
}

int main() {
    Circle c(2.0);
    Rectangle r(3.0, 4.0);

    printArea(c);    // 12.5664
    printArea(r);    // 12
    return 0;
}
```

### 10.2 逐个概念

- `class Circle : public Shape`：**继承**。`Circle` 拥有 `Shape` 的公开成员，且“Circle 是一种 Shape”。继承写 `: public 基类`，冒号是继承语法里的单冒号。
- `virtual`：**虚函数**，表示这个函数可以被派生类重写。通过基类的引用/指针调用它时，真正执行哪个版本由**对象的实际类型**决定。
- `= 0`：**纯虚函数**，只规定接口，不提供实现。含有纯虚函数的类叫**抽象类**，不能直接创建对象（`Shape s;` 错误），只能作为基类。
- `override`：明确表示“我在重写基类的虚函数”。写错了编译器会报错，**建议每次都写**。
- `virtual ~Shape() = default;`：**虚析构函数**。只要类会被当作多态基类使用，就应该加，否则通过基类指针删除派生对象时行为未定义。
- `void printArea(const Shape& shape)`：**多态**的体现。同一个 `shape.area()`，传入 `Circle` 时调用 `Circle::area`，传入 `Rectangle` 时调用 `Rectangle::area`。

> **多态要用引用或指针。** 如果参数写成 `void f(Shape s)`（按值），对象会被“切片”，只保留基类部分，多态失效。写 `Shape&`、`const Shape&` 或 `Shape*`。

- 用 `virtual` + `override` 是为了扩展，不是每个类都需要。简单数据类（如 `Student`）就不要硬套继承。
- 多个形状放进同一个容器时，以后会用 `std::vector<std::unique_ptr<Shape>>`（第 12 章）。

---

## 11. 模板初步：把类型留成“空”

如果要写一个“取两个数中较大者”的函数，对 `int` 和 `double` 都要能用，可以用**函数模板**：

```cpp
#include <iostream>

template <typename T>          // T 是一个类型占位符
T maxValue(T a, T b) {
    return (a > b) ? a : b;
}

int main() {
    std::cout << maxValue(3, 5) << '\n';         // 5，T 推断为 int
    std::cout << maxValue(2.5, 1.5) << '\n';     // 2.5，T 推断为 double
    return 0;
}
```

- `template <typename T>` 表示“下面的函数里，`T` 是一个待定的类型”。
- 调用时编译器根据实参**推导 `T` 是什么类型**，再自动生成对应版本的函数；这就是“编译期把类型填上”。
- `T` 只是类型占位符，可以换成任意合法名字，但习惯用 `T`。
- 同一个模板的两个实参类型必须推导一致。`maxValue(3, 4.5)` 会编译失败（`T` 推成 `int` 还是 `double` 冲突）；可以写 `maxValue<double>(3, 4.5)` 明确指定。
- 你其实已经用过类模板：`std::vector<int>` 和 `std::vector<double>` 是同一个 `vector` 模板填入不同类型的结果；`std::map<std::string, int>` 需要两个类型。
- 模板是 C++ 做“泛型”的方式。和 C 的 `#define` 宏不同：**宏只是文本替换，模板有真正类型检查**，由编译器按类型生成代码。
- 模板的报错往往很长。先看**第一行**说的实例化来源，再找自己调用处是否有类型不匹配。

这一章只要求会读、会写最简单的函数模板；类模板、模板特化等以后再说。

---

## 12. 现代 C++ 的常用工具

### 12.1 只读遍历：`const auto&`

第 6 章用 `for (int x : v)` 遍历时，每个元素都被拷贝了一份。`std::string` 这样的元素拷贝成本较高。更常用的是：

```cpp
std::vector<std::string> words = {"hello", "world"};

for (const auto& w : words) {      // 只读、不拷贝
    std::cout << w << '\n';
}

for (auto& w : words) {            // 要修改元素时用
    w += "!";
}
```

- `auto` 让编译器推断元素类型（这里是 `std::string`）；`&` 表示引用；`const` 表示只读。三者合起来：**不拷贝、不修改**。这是 C++ 中非常常见的写法。
- 需要修改时用 `auto&`；需要副本时直接 `auto x`。

### 12.2 Lambda：就近写一个小函数

有些函数只用一次，例如给排序指定“从大到小”的比较规则，不值得为它起个名字。**lambda** 可以直接写在用它的地方：

```cpp
#include <algorithm>
#include <iostream>
#include <vector>

int main() {
    std::vector<int> v = {3, 1, 4, 1, 5};

    std::sort(v.begin(), v.end(), [](int a, int b) {
        return a > b;                // a 应排在 b 前面时为 true → 降序
    });

    for (int x : v) {
        std::cout << x << ' ';       // 5 4 3 1 1
    }
    std::cout << '\n';

    auto add = [](int a, int b) { return a + b; };   // 一个可调用对象
    std::cout << add(2, 3) << '\n';                  // 5
    return 0;
}
```

- 格式：`[捕获列表](参数列表) { 函数体 }`。返回类型通常由编译器自动推导（这里由 `return` 语句推出）。
- `[]` 是**捕获列表**，决定 lambda 能不能用外部的局部变量：

```cpp
int factor = 3;
auto times = [factor](int x) { return x * factor; };  // 按值捕获 factor 的一份拷贝
std::cout << times(4) << '\n';                        // 12
```

- `[]`：不用外部变量；`[factor]`：按值捕获（拷贝一份）；`[&factor]`：按引用捕获（能修改外部变量，但注意外部变量的生命周期）。初学先掌握 `[]` 和 `[factor]` 即可。
- 看到 `auto fn = [](...) { ... };` 这样的写法，不要紧张：它只是“把一个小函数存进变量 `fn`”。

### 12.3 `enum class`：一组有名字的选项

```cpp
#include <iostream>

enum class Color { Red, Green, Blue };

int main() {
    Color c = Color::Green;

    if (c == Color::Green) {
        std::cout << "green\n";
    }

    switch (c) {
        case Color::Red:   std::cout << "red\n";   break;
        case Color::Green: std::cout << "green\n"; break;
        case Color::Blue:  std::cout << "blue\n";  break;
    }
    return 0;
}
```

- 用来表示“有限的几种状态”（颜色、方向、状态码等），比直接用 0、1、2 可读性强。
- `Color::Green` 必须带上 `Color::` 作用域前缀——这里用的是 `::`，不是单冒号 `:`。
- `enum class` 不会隐式转成整数，也不能拿别的枚举值比较，类型更安全。初学先不用管传统的不带 `class` 的 `enum`。

### 12.4 智能指针：不再手写 `delete`

用 `new` 在堆上创建对象后必须记得 `delete`，否则会内存泄漏；有异常时更容易忘记。现代 C++ 用**智能指针**让对象离开作用域时自动释放：

```cpp
#include <iostream>
#include <memory>

int main() {
    auto p = std::make_unique<int>(42);   // 创建一个 int，值为 42，交给 p 管理
    std::cout << *p << '\n';              // 42
    return 0;                              // 离开 main 时，p 自动销毁它管理的 int
}
```

- `std::unique_ptr<T>`：**独占所有权**的智能指针。同一时刻只有一个 `unique_ptr` 拥有对象；它不能复制，但可以移动。离开作用域时自动 `delete`。用 `std::make_unique<T>(构造参数...)` 创建。
- `std::shared_ptr<T>`：**共享所有权**，通过引用计数决定何时释放。用 `std::make_shared<T>(构造参数...)` 创建；只有确实需要多个地方共同拥有同一个对象时才用，多数情况用 `unique_ptr`。
- 智能指针的使用方式和指针很像：`p->area()` 调用成员，`*p` 取对象，`p.get()` 得到裸指针（少用）。
- 如果你的类有析构函数，它会在对象离开作用域、或智能指针释放对象时自动执行。这种“把资源生命周期交给对象管理”的思想叫 **RAII**。

保留第 10 章示例里的 `Shape`、`Circle`、`Rectangle` 三个类定义，去掉它的 `main`，再写下面的程序，就可以统一管理多个形状：

```cpp
// 前面需要第 10 章的 Shape、Circle、Rectangle 类定义
#include <iostream>
#include <memory>
#include <vector>

int main() {
    auto c = std::make_unique<Circle>(2.0);
    std::cout << c->area() << '\n';              // 12.5664

    std::vector<std::unique_ptr<Shape>> shapes;
    shapes.push_back(std::make_unique<Circle>(2.0));
    shapes.push_back(std::make_unique<Rectangle>(3.0, 4.0));

    for (const auto& s : shapes) {
        std::cout << s->area() << '\n';          // 12.5664 和 12
    }
    return 0;
}
```

> **现在的原则**：不用裸 `new` / `delete`。数组用 `std::vector`，字符串用 `std::string`，需要堆对象时用 `unique_ptr` / `shared_ptr`。

### 12.5 `std::map` 与结构化绑定

`std::map<键类型, 值类型>` 是“键 → 值”的字典，按键自动排序。

```cpp
#include <iostream>
#include <map>
#include <string>

int main() {
    std::map<std::string, int> scores;
    scores["Tom"] = 90;          // 键 "Tom" 对应值 90
    scores["Ann"] = 85;

    for (const auto& [name, score] : scores) {   // 结构化绑定：拆成 name 和 score
        std::cout << name << ": " << score << '\n';
    }
    // 输出按 key 的字典序：
    // Ann: 85
    // Tom: 90
    return 0;
}
```

- `scores["Tom"]` 按键取值；`scores.count("Tom")` 判断键是否存在（返回 0 或 1）。
- **注意**：`scores["不存在的人"]` 会**自动插入**这个键，值默认初始化（`int` 为 0）。只想查询不要用 `[]`，用 `count` 或 `find`。
- `for (const auto& [name, score] : scores)` 是 C++17 的**结构化绑定**：把 map 里的 `pair` 拆成两个有名字的变量，比写 `entry.first` / `entry.second` 好读。
- 只在乎平均查找速度、不在乎顺序时，以后可以了解 `std::unordered_map`。

### 12.6 异常处理：先会读

有些函数失败时会 `throw` 一个异常；没有捕获的话，程序会终止。用 `try / catch`：

```cpp
#include <iostream>
#include <stdexcept>

int main() {
    try {
        throw std::runtime_error("something went wrong");   // 抛出异常
        std::cout << "not reached\n";
    } catch (const std::exception& e) {                     // 捕获并处理
        std::cerr << "Error: " << e.what() << '\n';
    }
    return 0;
}
```

输出 `Error: something went wrong`。

- `try { ... }` 里抛出异常后，后面的代码不再执行，控制权转到匹配的 `catch`。
- `catch (const std::exception& e)` 能接住大多数标准异常；`e.what()` 给出错误说明。
- 异常用于“意外情况”，不要拿它代替正常的 `if` 判断。
- 初学阶段：**看得懂 `try/catch` 即可**，自己写程序时先少用。

---

## 13. 常见错误清单

1. **未初始化变量**：`int x; std::cout << x;` —— 读到不确定的值。定义时赋初值。
2. **把 `==` 写成 `=`**：`if (x = 0)` 是赋值，不是比较。打开编译器警告（`-Wall`）会提醒你。
3. **整数除法**：`7 / 2` 是 3。想要 3.5，写 `7 / 2.0` 或先转成 `double`。
4. **下标越界**：长度 5 的 vector，合法下标是 0～4；访问 `v[5]` 是未定义行为，不保证报错。
5. **改副本而不是改原对象**：
   `for (int x : v) x *= 2;` 不会改变 `v`；要改元素请用 `for (int& x : v)`。
6. **函数传值改不了实参**：普通 `int x` 参数是副本；需要把修改带回去，参数写成 `int& x`。
7. **漏写分号**：尤其是 `struct` / `class` 定义的花括号 `};`，以及函数声明末尾的 `;`。
8. **漏头文件**：`std::string` 要 `<string>`，`std::vector` 要 `<vector>`，`std::sort` 要 `<algorithm>`，`std::make_unique` 要 `<memory>`。
9. **字符串用单引号**：`'hello'` 错，`"hello"` 才对；`'a'` 是单个字符 `char`。
10. **多态时按值传基类对象**：写 `void f(const Shape& s)` 或 `Shape*`，不要写 `void f(Shape s)`（会切片）。
11. **忘了 `virtual` 或 `override`**：基类函数要 `virtual`，重写时写 `override`；多态基类的析构函数要 `virtual`。
12. **依赖未定义行为**：越界、解引用空指针、使用未初始化值，可能今天能跑、明天崩溃。不要靠“好像没报错”。

> 建议编译时加 `-Wall -Wextra`，警告往往能提前发现上面的错误。

---

## 14. 学习路线与练习

### 14.1 分阶段掌握

| 阶段 | 学什么 | 能做到 |
|---|---|---|
| 1 | 第 1～5 章 | 写带输入输出、分支、循环的小程序 |
| 2 | 第 6～8 章 | 用 `vector` / `string` 存数据，拆分函数，理解传值/传引用 |
| 3 | 第 9～10 章 | 自己设计类（属性、构造函数、成员函数），会用继承和多态 |
| 4 | 第 11～12 章 | 看懂模板，用 lambda、智能指针、map |

**不要跳着只看不写。** 每个阶段都做 2～3 个小练习，再往下走。

### 14.2 练习题（由易到难）

1. **温度转换**：输入一个摄氏温度，输出华氏温度 `F = C * 9 / 5 + 32`。用 `double`，保留两位小数可用 `std::fixed << std::setprecision(2)`（需 `<iomanip>`）。
2. **判断闰年**：输入年份，闰年条件为“能被 4 整除且不能被 100 整除，或能被 400 整除”。用 `if` 和 `%`、`&&`、`||`。
3. **FizzBuzz**：输出 1 到 100。3 的倍数输出 `Fizz`，5 的倍数输出 `Buzz`，15 的倍数输出 `FizzBuzz`，其余输出数字。
4. **统计成绩**：先输入整数 `n`，再输入 `n` 个整数存入 `std::vector<int>`，输出总和、平均值、最大值，并排序后输出。
5. **写函数**：完成 `void swap(int& a, int& b)` 交换两个整数；再写一个函数返回 vector 中的最大值。想一想哪些参数该用 `int`、哪些该用 `const std::vector<int>&`。
6. **设计 `BankAccount` 类**：有私有成员 `owner`、`balance`；提供构造函数、`deposit(double)`、`bool withdraw(double)`（余额不足返回 `false`）、`double balance() const`。写 `main` 测试。
7. **形状面积**：用第 10 章的 `Shape` 体系，增加一个 `Triangle` 类；把圆形、矩形、三角形放进 `std::vector<std::unique_ptr<Shape>>`，遍历输出各自面积。
8. **词频统计**：从标准输入读入若干单词（用 `std::cin >> word` 读到输入结束），用 `std::map<std::string, int>` 统计每个单词出现次数，再输出。
9. **综合小项目**：命令行“通讯录”——`struct Contact` 存姓名、电话；用 `std::vector<Contact>` 保存；实现添加、按姓名查找、列出全部、删除四个功能，用循环和 `if` 做菜单。
10. **读别人的代码**：找一段 30～50 行的 C++ 程序，尝试说出每一行的作用、哪些是类、哪些是引用、哪里发生了多态。

### 14.3 学完自测

合上笔记，试着回答：

- [ ] `7 / 2` 和 `7 / 2.0` 分别是什么？为什么？
- [ ] `int& r = a;` 和 `int* p = &a;` 有什么区别？
- [ ] “传值”和“传引用”分别什么时候用？为什么大字符串参数写 `const std::string&`？
- [ ] 构造函数什么时候调用？`public` 和 `private` 的区别是什么？
- [ ] `virtual`、`override`、`= 0` 各自是什么作用？
- [ ] `std::vector<int> v` 和 `std::vector<std::string> v` 为什么是同一个模板？
- [ ] `[]` 捕获列表用来干什么？`unique_ptr` 解决什么问题？
- [ ] 能独立写出一个含构造函数、私有成员、`const` 成员函数的类吗？

### 14.4 接下来学什么

- 把 **STL** 用熟：`vector`、`string`、`map`、`set`、排序和查找算法、迭代器。
- 深入 **类**：拷贝构造、拷贝赋值、移动语义、析构函数、`static` 成员、运算符重载。
- **RAII 与智能指针**：自己管理资源的类怎么写。
- **文件输入输出**：`std::ifstream` / `std::ofstream`。
- **编译与调试**：多文件、头文件、`#pragma once`、`gdb` / IDE 调试器、读编译错误。
- 如果以后学 **Qt**：Qt 的类、继承、`const` 成员函数、引用传参都会大量出现；届时再学信号槽、`QObject` 等框架概念。

---

## 附录：易混符号速查

| 符号 | 名称 / 场景 | 例子 | 含义 |
|---|---|---|---|
| `::` | 作用域解析 | `std::cout`、`Color::Red`、`Math::square` | “在某个作用域里面找这个名字” |
| `:` | 多种分隔符 | `class Circle : public Shape`、`public:`、`for (int x : v)` | 不是运算符，含义看上下文 |
| `.` | 成员访问 | `s.name`、`c.add(3)` | 对象.成员 |
| `->` | 指针成员访问 | `p->area()` | 等价于 `(*p).area()` |
| `&` | 引用声明 / 取地址 | `int& r = a;`、`&a` | 放在类型里是引用；放在表达式里是取地址 |
| `*` | 指针声明 / 解引用 / 乘法 | `int* p;`、`*p`、`a * b` | 按位置判断 |
| `[]` | 下标 / lambda 捕获列表 | `v[0]`、`[x](int a){ ... }` | 下标访问 / 捕获外部变量 |
| `#include` | 预处理指令 | `#include <vector>` | 引入头文件，行尾不加分号 |
| `//`、`/* */` | 注释 | `// 说明` | 编译器忽略 |
| `;` | 语句结束 | `int a = 1;` | 漏掉会编译错误 |
| `nullptr` | 空指针 | `int* p = nullptr;` | 不指向任何对象 |
| `auto` | 类型推导 | `auto n = 42;` | 由初值推断类型 |
| `const` | 只读 | `const int N = 10;`、`int f() const` | 变量不可改 / 成员函数不修改对象 |

---

**最后一句**：C++ 语法看起来多，但写小程序真正反复用的就是：**变量、if/for、函数、vector/string、class、引用**。先把这几样写熟，再慢慢扩展。遇到看不懂的写法，先问自己“它的类型是什么、它属于谁、它是拷贝还是引用”，大部分问题就能拆开。


