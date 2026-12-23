#pragma once
#include <Geode/Geode.hpp>
#include <filesystem>
#if __has_include(<asp/fs/std.hpp>)
#include <asp/fs/std.hpp>
#endif

// Geode 5.x hands out std::filesystem::path, Geode 6.x has its own path type.
// Everything in the mod uses std paths and converts at the border.
namespace moz::paths {
    template <class T>
    std::filesystem::path toStd(T const& p) {
        if constexpr (std::is_convertible_v<T, std::filesystem::path>) return p;
        else return p.toStdPath().unwrapOr(std::filesystem::path());
    }
    inline std::string text(std::filesystem::path const& p) {
        auto u = p.u8string();
        return std::string(u.begin(), u.end());
    }
    // for passing a std path to Geode functions
    template <class M = geode::Mod>
    auto native(std::filesystem::path const& p) {
        using Theirs = std::remove_cvref_t<decltype(std::declval<M&>().getSaveDir())>;
        if constexpr (std::is_same_v<Theirs, std::filesystem::path>) return p;
        else return text(p);
    }
    inline std::filesystem::path saveDir() { return toStd(geode::Mod::get()->getSaveDir()); }
    inline std::filesystem::path packagePath() { return toStd(geode::Mod::get()->getPackagePath()); }
}
