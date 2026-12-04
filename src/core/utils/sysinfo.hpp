#pragma once

#include <QString>
#include <QSysInfo>
#include <QtGlobal>

#include <format>
#include <string>
#include <string_view>

// NOLINTBEGIN(readability-identifier-naming)
// NOLINTBEGIN(readability-avoid-nested-conditional-operator)
namespace utils::sysinfo
{

// clang-cl / clang 同时定义 _MSC_VER, 因此 clang 必须优先判断
#if defined(__clang__)
#    if defined(__apple_build_version__)
inline constexpr std::string_view k_compiler_name = "Apple Clang";
#    else
inline constexpr std::string_view k_compiler_name = "Clang";
#    endif
inline constexpr int k_compiler_major = __clang_major__;
inline constexpr int k_compiler_minor = __clang_minor__;
inline constexpr int k_compiler_patch = __clang_patchlevel__;
#elif defined(_MSC_VER)
inline constexpr std::string_view k_compiler_name = "MSVC";
#    if defined(_MSC_FULL_VER)
// _MSC_FULL_VER: 194435218 → 19.44.35218
inline constexpr int k_compiler_major = _MSC_FULL_VER / 10000000;
inline constexpr int k_compiler_minor = _MSC_FULL_VER / 100000 % 100;
inline constexpr int k_compiler_patch = _MSC_FULL_VER % 100000;
#    else
inline constexpr int k_compiler_major = _MSC_VER / 100;
inline constexpr int k_compiler_minor = _MSC_VER % 100;
inline constexpr int k_compiler_patch = 0;
#    endif
#elif defined(__GNUC__)
inline constexpr std::string_view k_compiler_name = "GCC";
inline constexpr int k_compiler_major             = __GNUC__;
inline constexpr int k_compiler_minor             = __GNUC_MINOR__;
#    ifdef __GNUC_PATCHLEVEL__
inline constexpr int k_compiler_patch = __GNUC_PATCHLEVEL__;
#    else
inline constexpr int k_compiler_patch = 0;
#    endif
#else
inline constexpr std::string_view k_compiler_name = "Unknown";
inline constexpr int k_compiler_major             = 0;
inline constexpr int k_compiler_minor             = 0;
inline constexpr int k_compiler_patch             = 0;
#endif

// MSVC 未开启 /Zc:__cplusplus 时 __cplusplus 恒为 199711L, 以 _MSVC_LANG 为准
#if defined(_MSVC_LANG) && _MSVC_LANG > __cplusplus
inline constexpr long k_cxx_standard = _MSVC_LANG;
#else
inline constexpr long k_cxx_standard = __cplusplus;
#endif

inline constexpr std::string_view k_cxx_standard_name =
    k_cxx_standard >= 202400L   ? std::string_view{"C++26"}
    : k_cxx_standard >= 202100L ? std::string_view{"C++23"}
    : k_cxx_standard >= 202002L ? std::string_view{"C++20"}
    : k_cxx_standard >= 201703L ? std::string_view{"C++17"}
    : k_cxx_standard >= 201402L ? std::string_view{"C++14"}
    : k_cxx_standard >= 201103L ? std::string_view{"C++11"}
                                : std::string_view{"C++03"};

/// 编译期信息: 编译器、C++ 标准、链接的 Qt 版本、构建时间
inline std::string build_info()
{
    return std::format("Compiler: {} {}.{}.{}\n"
                       "C++ standard: {}\n"
                       "Qt: {}\n"
                       "Built at: {} {}",
                       k_compiler_name, k_compiler_major, k_compiler_minor, k_compiler_patch,
                       k_cxx_standard_name, QT_VERSION_STR, __DATE__, __TIME__);
}

/// 运行环境信息: 操作系统、内核、CPU 架构
inline std::string current_system_info()
{
    return std::format(
        "OS: {}\n"
        "Kernel: {} {}\n"
        "Architecture: {}",
        QSysInfo::prettyProductName().toStdString(), QSysInfo::kernelType().toStdString(),
        QSysInfo::kernelVersion().toStdString(), QSysInfo::currentCpuArchitecture().toStdString());
}
} // namespace utils::sysinfo
// NOLINTEND(readability-avoid-nested-conditional-operator)
// NOLINTEND(readability-identifier-naming)
