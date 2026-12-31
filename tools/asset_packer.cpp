#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

struct Entry {
    std::string virtualPath;
    std::string mimeType;
    std::vector<uint8_t> data;
};

std::string ToLower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    });
    return s;
}

std::string GuessMime(const fs::path& p) {
    std::string ext = ToLower(p.extension().string());
    if (ext == ".json") return "application/json; charset=utf-8";
    if (ext == ".png") return "image/png";
    if (ext == ".jpg" || ext == ".jpeg") return "image/jpeg";
    if (ext == ".webp") return "image/webp";
    if (ext == ".gif") return "image/gif";
    if (ext == ".bmp") return "image/bmp";
    if (ext == ".mp3") return "audio/mpeg";
    if (ext == ".wav") return "audio/wav";
    if (ext == ".m4a") return "audio/mp4";
    if (ext == ".aac") return "audio/aac";
    if (ext == ".flac") return "audio/flac";
    return "application/octet-stream";
}

void WriteU32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
}

void WriteObfString(std::vector<uint8_t>& out, const std::string& s, uint8_t key) {
    WriteU32(out, static_cast<uint32_t>(s.size()));
    for (size_t i = 0; i < s.size(); ++i) {
        out.push_back(static_cast<uint8_t>(s[i]) ^ static_cast<uint8_t>(key + i * 13));
    }
}

void CollectDir(const fs::path& dir, const std::string& hostPrefix, std::vector<Entry>& entries) {
    if (!fs::exists(dir)) return;

    std::vector<fs::path> paths;
    for (const auto& it : fs::recursive_directory_iterator(dir)) {
        if (!it.is_regular_file()) continue;
        paths.push_back(it.path());
    }
    std::sort(paths.begin(), paths.end());

    for (const auto& p : paths) {
        std::string ext = ToLower(p.extension().string());
        if (ext == ".txt" || ext == ".md" || ext == ".ico") {
            continue;
        }

        std::ifstream in(p, std::ios::binary);
        if (!in) continue;
        std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());

        std::string rel = fs::relative(p, dir).generic_string();
        Entry e;
        e.virtualPath = hostPrefix + "/" + ToLower(rel);
        e.mimeType = GuessMime(p);
        e.data = std::move(bytes);
        entries.push_back(std::move(e));
    }
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::cerr << "Usage: asset_packer <assets_dir> <output_pak> [rc_to_touch]\n";
        return 1;
    }

    fs::path assetsDir = argv[1];
    fs::path outFile = argv[2];

    std::vector<Entry> entries;
    CollectDir(assetsDir, "assets.local", entries);

    std::vector<uint8_t> blob;
    blob.insert(blob.end(), {'F', 'W', 'P', 'K'});
    WriteU32(blob, static_cast<uint32_t>(entries.size()));

    uint32_t seedCounter = 0x4D;
    for (const auto& e : entries) {
        WriteObfString(blob, e.virtualPath, 0xA7);
        WriteObfString(blob, e.mimeType, 0x5C);
        WriteU32(blob, static_cast<uint32_t>(e.data.size()));
        uint32_t seed = (seedCounter += 0x37);
        WriteU32(blob, seed);

        size_t base = blob.size();
        blob.resize(base + e.data.size());
        for (size_t i = 0; i < e.data.size(); ++i) {
            blob[base + i] = e.data[i] ^ static_cast<uint8_t>((seed + i * 31) & 0xFF);
        }
    }

    if (fs::exists(outFile)) {
        std::ifstream existing(outFile, std::ios::binary);
        std::vector<uint8_t> prev((std::istreambuf_iterator<char>(existing)), std::istreambuf_iterator<char>());
        if (prev == blob) {
            std::cout << "assets.pak up to date (" << entries.size() << " files, " << blob.size() << " bytes)\n";
            return 0;
        }
    }

    if (!outFile.parent_path().empty()) {
        fs::create_directories(outFile.parent_path());
    }
    std::ofstream out(outFile, std::ios::binary | std::ios::trunc);
    if (!out) {
        std::cerr << "Failed to write " << outFile << "\n";
        return 1;
    }
    out.write(reinterpret_cast<const char*>(blob.data()), static_cast<std::streamsize>(blob.size()));
    out.close();

    if (argc >= 4) {
        fs::path rcPath = argv[3];
        std::error_code ec;
        if (fs::exists(rcPath, ec)) {
            fs::last_write_time(rcPath, fs::file_time_type::clock::now(), ec);
        }
    }

    std::cout << "Packed " << entries.size() << " files into " << outFile << " (" << blob.size() << " bytes)\n";
    return 0;
}
