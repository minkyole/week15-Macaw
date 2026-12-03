#include "NetProtocol.h"
#include "Asset/FAssetManager.h"
#include "Core/FilePath.h"
#include "Engine/FProject.h"

#include <array>
#include <format>
#include <fstream>

namespace Game {

    Core::FString DescribeNetMap(const Engine::FProject& Project, const Core::FString& Scene, Core::FString& Error) {
        if (Scene.empty() || Scene.size() > 1900 || Scene.find_first_of("\r\n") != Core::FString::npos || Scene.find('\0') != Core::FString::npos) {
            Error = "Invalid network map path.";
            return {};
        }

        const auto Path{Project.GetAssets()->ResolvePath(Core::FilePath::FromUtf8(Scene), Error)};
        if (Path.empty()) {
            return {};
        }

        std::ifstream File{Path, std::ios::binary};
        if (!File) {
            Error = std::format("Cannot open map '{}'.", Scene);
            return {};
        }

        std::array<char, 65536> Buffer{};
        Uint64 Fingerprint{14695981039346656037ull};
        while (File) {
            File.read(Buffer.data(), static_cast<std::streamsize>(Buffer.size()));
            const std::streamsize Count{File.gcount()};
            for (std::streamsize Index{}; Index < Count; ++Index) {
                Fingerprint ^= static_cast<unsigned char>(Buffer[static_cast<std::size_t>(Index)]);
                Fingerprint *= 1099511628211ull;
            }
        }
        if (File.bad() || !File.eof()) {
            Error = std::format("Cannot read map '{}'.", Scene);
            return {};
        }

        return std::format("{}\n{:016x}", Scene, Fingerprint);
    }

}
