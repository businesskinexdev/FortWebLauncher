#pragma once

#include "common.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

struct PakEntryView {
    std::string mimeType;
    const uint8_t* dataPtr = nullptr;
    uint32_t dataSize = 0;
    uint32_t seed = 0;
};

class PakArchive {
public:
    bool LoadFromResource(HINSTANCE hInstance) {
        entries_.clear();
        HRSRC res = FindResourceW(hInstance, MAKEINTRESOURCEW(IDR_ASSETS_PAK), RT_RCDATA);
        if (!res) return false;
        DWORD size = SizeofResource(hInstance, res);
        if (size < 8) return false;
        HGLOBAL loaded = LoadResource(hInstance, res);
        if (!loaded) return false;
        const auto* ptr = static_cast<const uint8_t*>(LockResource(loaded));
        if (!ptr) return false;
        return Parse(ptr, size);
    }

    bool Has(const std::string& virtualPath) const {
        return entries_.find(Normalize(virtualPath)) != entries_.end();
    }

    bool Read(const std::string& virtualPath, std::vector<uint8_t>& outBytes, std::string& outMime) const {
        auto it = entries_.find(Normalize(virtualPath));
        if (it == entries_.end()) return false;
        const auto& e = it->second;
        outMime = e.mimeType;
        outBytes.resize(e.dataSize);
        for (uint32_t i = 0; i < e.dataSize; ++i) {
            outBytes[i] = e.dataPtr[i] ^ static_cast<uint8_t>((e.seed + i * 31) & 0xFF);
        }
        return true;
    }

private:
    static std::string Normalize(std::string s) {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
            return static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
        });
        return s;
    }

    static bool ReadU32(const uint8_t* base, size_t total, size_t& pos, uint32_t& out) {
        if (pos + 4 > total) return false;
        out = static_cast<uint32_t>(base[pos]) |
              (static_cast<uint32_t>(base[pos + 1]) << 8) |
              (static_cast<uint32_t>(base[pos + 2]) << 16) |
              (static_cast<uint32_t>(base[pos + 3]) << 24);
        pos += 4;
        return true;
    }

    static bool ReadObfString(const uint8_t* base, size_t total, size_t& pos, uint8_t key, std::string& out) {
        uint32_t len = 0;
        if (!ReadU32(base, total, pos, len)) return false;
        if (pos + len > total) return false;
        out.resize(len);
        for (uint32_t i = 0; i < len; ++i) {
            out[i] = static_cast<char>(base[pos + i] ^ static_cast<uint8_t>(key + i * 13));
        }
        pos += len;
        return true;
    }

    bool Parse(const uint8_t* base, size_t total) {
        if (total < 8 || base[0] != 'F' || base[1] != 'W' || base[2] != 'P' || base[3] != 'K') {
            return false;
        }
        size_t pos = 4;
        uint32_t count = 0;
        if (!ReadU32(base, total, pos, count)) return false;

        for (uint32_t i = 0; i < count; ++i) {
            std::string path;
            std::string mime;
            uint32_t dataSize = 0;
            uint32_t seed = 0;
            if (!ReadObfString(base, total, pos, 0xA7, path)) return false;
            if (!ReadObfString(base, total, pos, 0x5C, mime)) return false;
            if (!ReadU32(base, total, pos, dataSize)) return false;
            if (!ReadU32(base, total, pos, seed)) return false;
            if (pos + dataSize > total) return false;

            PakEntryView view;
            view.mimeType = std::move(mime);
            view.dataPtr = base + pos;
            view.dataSize = dataSize;
            view.seed = seed;
            entries_[Normalize(path)] = std::move(view);
            pos += dataSize;
        }
        return true;
    }

    std::unordered_map<std::string, PakEntryView> entries_;
};
