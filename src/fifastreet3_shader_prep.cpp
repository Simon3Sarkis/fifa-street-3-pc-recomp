// fifastreet3 - shader preparation at first start (see fifastreet3_shader_prep.h).
//
// The port's shader cache has two files per GPU path: 4541083B.xsh (guest shader microcode, each
// keyed by the XXH3 of its big-endian words) and 4541083B.<fbo|fsi>.vk.xpso (pipeline
// descriptions: shader hashes plus render states). At start the SDK builds every pipeline listed
// there, which takes well under a second. A new player's cache is empty, so without this each
// shader and pipeline is built the first time a scene shows it: frames held back or late.
//
// tools/make_shader_prep.py turns the caches of test runs into fifastreet3_shader_prep.inc: for
// each shader, where its microcode is in the game files and the few words the game rewrites at run
// time (vertex fetch instructions, set from each model's vertex layout); and the pipeline
// descriptions. Here those shaders are rebuilt from the player's own files, each checked against
// its hash, and appended to the cache with the pipelines that use them.

#include "fifastreet3_shader_prep.h"

#include "fifastreet3_button_art.h"  // RefPackDecompress

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <set>
#include <span>
#include <string>
#include <vector>

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/filesystem/entry.h>
#include <rex/filesystem/file.h>
#include <rex/filesystem/vfs.h>
#include <rex/logging.h>

#define XXH_INLINE_ALL
#include <xxhash.h>

REXCVAR_DEFINE_BOOL(fs3_prepare_shaders, true, "FIFA Street 3",
                    "Build the game's shaders from its files at start (first start: no stutter "
                    "while they are first used).")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

namespace fs3 {
namespace {

struct PrepShader {
  uint64_t hash;
  uint32_t type;  // 0 vertex, 1 pixel (the cache's ShaderStoredHeader bit)
  uint32_t archive;
  uint32_t entry;
  uint32_t word_offset;
  uint32_t dword_count;
  uint32_t patch_first;
  uint32_t patch_count;
};
struct PrepPatch {
  uint32_t word;
  uint32_t value;
};

#include "fifastreet3_shader_prep.inc"

constexpr size_t kPipelineRecordSize = 68;  // description hash + PipelineDescription
constexpr uint32_t kGenericRead = 0x80000000;

uint32_t ReadBE32(const uint8_t* p) {
  return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3];
}

bool ReadGameFile(rex::filesystem::VirtualFileSystem* vfs, const char* path,
                  std::vector<uint8_t>& out) {
  rex::filesystem::Entry* entry = vfs->ResolvePath(path);
  if (!entry) {
    return false;
  }
  rex::filesystem::File* file = nullptr;
  if (XFAILED(entry->Open(kGenericRead, &file)) || !file) {
    return false;
  }
  out.resize(entry->size());
  size_t read = 0;
  const bool ok =
      !XFAILED(file->ReadSync(std::span<uint8_t>(out), 0, &read)) && read == out.size();
  file->Destroy();
  return ok;
}

// BIG4 / BIGF archive: entry name -> decompressed data.
std::map<std::string, std::vector<uint8_t>> ReadArchive(const std::vector<uint8_t>& big,
                                                       const std::set<std::string>& wanted) {
  std::map<std::string, std::vector<uint8_t>> entries;
  if (big.size() < 16 || (std::memcmp(big.data(), "BIG4", 4) && std::memcmp(big.data(), "BIGF", 4))) {
    return entries;
  }
  const uint32_t count = ReadBE32(big.data() + 8);
  size_t p = 16;
  for (uint32_t i = 0; i < count && p + 9 <= big.size(); ++i) {
    const uint32_t offset = ReadBE32(big.data() + p);
    const uint32_t size = ReadBE32(big.data() + p + 4);
    p += 8;
    const auto* name_start = reinterpret_cast<const char*>(big.data() + p);
    const size_t name_len = strnlen(name_start, big.size() - p);
    std::string name(name_start, name_len);
    p += name_len + 1;
    if (!wanted.count(name) || size_t(offset) + size > big.size()) {
      continue;
    }
    const uint8_t* data = big.data() + offset;
    if (size > 2 && data[1] == 0xFB) {
      entries[name] = RefPackDecompress(data, size);
    } else {
      entries[name].assign(data, data + size);
    }
  }
  return entries;
}

std::vector<uint8_t> ReadWholeFile(const std::filesystem::path& path) {
  std::vector<uint8_t> data;
  FILE* f = rex::filesystem::OpenFile(path, "rb");
  if (!f) {
    return data;
  }
  std::error_code ec;
  data.resize(size_t(std::filesystem::file_size(path, ec)));
  data.resize(fread(data.data(), 1, data.size(), f));
  fclose(f);
  return data;
}

// Opens a cache file for appending. Its header must match `header` (a new file gets it); a
// truncated last record is cut off. `valid` gets the file's records (after the header).
FILE* OpenCacheForAppend(const std::filesystem::path& path, std::span<const uint8_t> header,
                         std::vector<uint8_t>& valid,
                         const std::function<size_t(std::span<const uint8_t>)>& record_size) {
  std::vector<uint8_t> data = ReadWholeFile(path);
  valid.clear();
  if (!data.empty()) {
    if (data.size() < header.size() ||
        std::memcmp(data.data(), header.data(), header.size()) != 0) {
      return nullptr;  // another storage version: the SDK starts it over, leave it to the SDK
    }
    size_t p = header.size();
    while (p < data.size()) {
      const size_t n = record_size(std::span<const uint8_t>(data).subspan(p));
      if (!n || p + n > data.size()) {
        break;
      }
      p += n;
    }
    valid.assign(data.begin() + header.size(), data.begin() + p);
    if (p != data.size()) {
      std::error_code ec;
      std::filesystem::resize_file(path, p, ec);
      if (ec) {
        return nullptr;
      }
    }
  }
  FILE* f = rex::filesystem::OpenFile(path, "ab");
  if (f && data.empty()) {
    fwrite(header.data(), 1, header.size(), f);
  }
  return f;
}

size_t ShaderRecordSize(std::span<const uint8_t> d) {
  if (d.size() < 12) {
    return 0;
  }
  uint32_t word;
  std::memcpy(&word, d.data() + 8, 4);
  return 12 + size_t(word & 0x7FFFFFFF) * 4;
}

}  // namespace

void PrepareShaders(rex::filesystem::VirtualFileSystem* vfs,
                    const std::filesystem::path& cache_root) {
  if (!REXCVAR_GET(fs3_prepare_shaders) || !vfs || cache_root.empty()) {
    return;
  }
  const auto start = std::chrono::steady_clock::now();
  const auto dir = cache_root / "shaders" / "shareable";
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);

  // Shaders already in the cache.
  std::vector<uint8_t> existing;
  FILE* xsh = OpenCacheForAppend(dir / "4541083B.xsh", kPrepXshHeader, existing, ShaderRecordSize);
  if (!xsh) {
    REXLOG_WARN("fs3: shader preparation skipped (the shader cache file can't be used)");
    return;
  }
  std::set<uint64_t> have;
  for (size_t p = 0; p < existing.size();) {
    uint64_t hash;
    std::memcpy(&hash, existing.data() + p, 8);
    have.insert(hash);
    p += ShaderRecordSize(std::span<const uint8_t>(existing).subspan(p));
  }

  // Rebuild the missing ones from the game files.
  std::set<std::string> wanted[std::size(kPrepArchives)];
  for (const PrepShader& s : kPrepShaders) {
    if (!have.count(s.hash)) {
      wanted[s.archive].insert(kPrepEntries[s.entry]);
    }
  }
  size_t added_shaders = 0, failed_shaders = 0;
  for (size_t a = 0; a < std::size(kPrepArchives); ++a) {
    if (wanted[a].empty()) {
      continue;
    }
    std::vector<uint8_t> big;
    if (!ReadGameFile(vfs, kPrepArchives[a], big)) {
      REXLOG_WARN("fs3: shader preparation: {} not found", kPrepArchives[a]);
      continue;
    }
    const auto entries = ReadArchive(big, wanted[a]);
    std::vector<uint8_t> ucode;
    for (const PrepShader& s : kPrepShaders) {
      if (s.archive != a || have.count(s.hash)) {
        continue;
      }
      const auto it = entries.find(kPrepEntries[s.entry]);
      const size_t bytes = size_t(s.dword_count) * 4;
      if (it == entries.end() || (size_t(s.word_offset) * 4 + bytes) > it->second.size()) {
        ++failed_shaders;
        continue;
      }
      ucode.assign(it->second.begin() + size_t(s.word_offset) * 4,
                   it->second.begin() + size_t(s.word_offset) * 4 + bytes);
      for (uint32_t i = 0; i < s.patch_count; ++i) {
        const PrepPatch& patch = kPrepPatches[s.patch_first + i];
        if (patch.word >= s.dword_count) {
          continue;
        }
        uint8_t* w = ucode.data() + size_t(patch.word) * 4;
        w[0] = uint8_t(patch.value >> 24);
        w[1] = uint8_t(patch.value >> 16);
        w[2] = uint8_t(patch.value >> 8);
        w[3] = uint8_t(patch.value);
      }
      if (XXH3_64bits(ucode.data(), ucode.size()) != s.hash) {
        ++failed_shaders;  // another game version: this shader builds when first used
        continue;
      }
      const uint32_t word = s.dword_count | (s.type << 31);
      fwrite(&s.hash, 8, 1, xsh);
      fwrite(&word, 4, 1, xsh);
      fwrite(ucode.data(), 1, ucode.size(), xsh);
      have.insert(s.hash);
      ++added_shaders;
    }
  }
  fclose(xsh);

  // Pipelines whose shaders are all in the cache now.
  size_t added_pipelines = 0;
  auto add_pipelines = [&](const char* file, std::span<const uint8_t> header,
                           std::span<const uint8_t> records, size_t count) {
    std::vector<uint8_t> present;
    FILE* f = OpenCacheForAppend(dir / file, header, present,
                                 [](std::span<const uint8_t> d) {
                                   return d.size() >= kPipelineRecordSize ? kPipelineRecordSize
                                                                          : size_t(0);
                                 });
    if (!f) {
      return;
    }
    std::set<uint64_t> present_hashes;
    for (size_t p = 0; p + kPipelineRecordSize <= present.size(); p += kPipelineRecordSize) {
      uint64_t hash;
      std::memcpy(&hash, present.data() + p, 8);
      present_hashes.insert(hash);
    }
    for (size_t i = 0; i < count; ++i) {
      const uint8_t* r = records.data() + i * kPipelineRecordSize;
      uint64_t hash, vs, ps;
      std::memcpy(&hash, r, 8);
      std::memcpy(&vs, r + 8, 8);
      std::memcpy(&ps, r + 24, 8);
      if (present_hashes.count(hash) || !have.count(vs) || (ps && !have.count(ps))) {
        continue;
      }
      fwrite(r, 1, kPipelineRecordSize, f);
      ++added_pipelines;
    }
    fclose(f);
  };
  add_pipelines("4541083B.fbo.vk.xpso", kPrepXpsoHeaderFbo, kPrepPipelinesFbo,
                kPrepPipelineCountFbo);
  add_pipelines("4541083B.fsi.vk.xpso", kPrepXpsoHeaderFsi, kPrepPipelinesFsi,
                kPrepPipelineCountFsi);

  const double ms =
      std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
  if (added_shaders || added_pipelines || failed_shaders) {
    REXLOG_INFO("fs3: shader preparation: {} shaders and {} pipelines added from the game files "
                "({} not matching this game version), {:.0f} ms",
                added_shaders, added_pipelines, failed_shaders, ms);
  }
}

}  // namespace fs3
