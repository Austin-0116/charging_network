#pragma once

#include <iostream>
#include <sstream>
#include <string>
#include <type_traits>

// ============================================================
// 轻量断言工具：不引入第三方测试框架，core_tests 纯 C++17 可独立运行。
// 写法参考 T06-充电网10天从零学习与实施方案.md Day2：
// “check(condition, message) 失败累积、最终返回非零”。
// ============================================================

namespace t06 {
namespace test {

template <typename T>
auto printable(const T &value) {
    if constexpr (std::is_enum_v<T>) {
        return static_cast<std::underlying_type_t<T>>(value);
    } else {
        return value;
    }
}

class Runner {
public:
    void section(const std::string &name) {
        std::cout << "\n== " << name << " ==\n";
        ++sections_;
    }

    void check(bool condition, const std::string &description,
               const char *file, int line) {
        ++checks_;
        if (!condition) {
            ++failures_;
            std::cerr << "[FAIL] " << file << ":" << line << " - " << description << '\n';
        }
    }

    template <typename A, typename B>
    void checkEqual(const A &actual, const B &expected, const std::string &description,
                    const char *file, int line) {
        ++checks_;
        if (!(actual == expected)) {
            ++failures_;
            std::ostringstream oss;
            oss << description << "（期望=" << printable(expected)
                << "，实际=" << printable(actual) << "）";
            std::cerr << "[FAIL] " << file << ":" << line << " - " << oss.str() << '\n';
        }
    }

    int summary() const {
        std::cout << "\n----------------------------------------\n"
                  << "core_tests: " << sections_ << " 组, " << checks_ << " 项断言, "
                  << failures_ << " 项失败\n";
        return failures_ == 0 ? 0 : 1;
    }

private:
    int sections_ = 0;
    int checks_ = 0;
    int failures_ = 0;
};

inline Runner &runner() {
    static Runner instance;
    return instance;
}

}  // namespace test
}  // namespace t06

#define CHECK(...) ::t06::test::runner().check((__VA_ARGS__), #__VA_ARGS__, __FILE__, __LINE__)
#define CHECK_EQ(actual, expected) \
    ::t06::test::runner().checkEqual((actual), (expected), #actual " == " #expected, __FILE__, __LINE__)
#define CHECK_MSG(cond, msg) ::t06::test::runner().check((cond), (msg), __FILE__, __LINE__)
