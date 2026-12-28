// SPDX-License-Identifier: GPL-3.0-only
#include "desktop.h"
#include "files.h"
#include "WanxiangModelResume.h"
#include <curl/curl.h>
#include <cerrno>
#include <exception>
#include <memory>
#include <strings.h>

namespace wanxiang {
namespace {
using namespace weasel::model_resume;
constexpr char filename[] = "wanxiang-lts-zh-hans.dlm";
constexpr char magic[] = "Rime::EvoGrammar/2";
constexpr const char *sources[] = {
    "https://cnb.cool/amzxyz/rime-wanxiang/-/releases/download/model/wanxiang-lts-zh-hans.dlm",
    "https://github.com/amzxyz/rime-wanxiang-data/releases/download/LTS/wanxiang-lts-zh-hans.dlm"
};

struct Progress {
    WXDownloadProgress report;
    void *context;
    int percent = -1;

    void update(uint64_t written, uint64_t total) {
        const int value = total ? static_cast<int>(written * 100 / total) : 0;
        if (report && value != percent) {
            percent = value;
            report(value, context);
        }
    }
};

std::wstring wide(const string &s) { return {s.begin(), s.end()}; }

struct Prefix {
    uint64_t offset = 0, total = 0;
    string tag;
};

// A resume validator only applies to the representation at its own origin.
struct Partial {
    fs::path part, meta;
    Partial(const fs::path &cache, const string &id)
        : part(cache / (id + ".part")), meta(cache / (id + ".resume")) {}

    Prefix load() const {
        if (!regular(part) || !regular(meta) || fs::file_size(meta) > 1100)
            return {};
        const auto text = read(meta, 1100);
        const auto sep = text.find('\n');
        Prefix saved;
        if (sep == string::npos || sep + 2 >= text.size() || text.back() != '\n' ||
            !StrongETag(wide(text.substr(0, sep))) ||
            !Number(wide(text.substr(sep + 1, text.size() - sep - 2)), saved.total) ||
            saved.total < kMinBytes)
            return {};
        saved.tag = text.substr(0, sep);
        saved.offset = fs::file_size(part);
        if (!saved.offset || saved.offset > saved.total || fs::hard_link_count(part) != 1)
            return {};
        // If the process exited just before publication, revalidate the last byte.
        if (saved.offset == saved.total) --saved.offset;
        return saved;
    }

    void reset() const {
        if (regular(meta)) fs::remove(meta);
        if (regular(part)) fs::remove(part);
    }
};

enum class Outcome { Done, Interrupted, Invalid, Unavailable };

struct Transfer {
    Progress &progress;
    const Partial &files;
    Prefix saved;
    CURL *curl;
    string length, range, tag, encoding;
    std::exception_ptr failure;
    int fd = -1;
    bool invalid = false;

    Transfer(Progress &p, const Partial &f, CURL *handle)
        : progress(p), files(f), saved(f.load()), curl(handle) {}
    ~Transfer() { if (fd >= 0) close(fd); }
    Transfer(const Transfer &) = delete;

    static size_t header(char *ptr, size_t a, size_t b, void *ctx) noexcept {
        auto &t = *static_cast<Transfer *>(ctx);
        try {
            std::string_view line(ptr, a * b);
            if (line.substr(0, 5) == "HTTP/") {
                t.length.clear(); t.range.clear(); t.tag.clear(); t.encoding.clear();
            } else if (auto pos = line.find(':'); pos != line.npos) {
                string key(line.substr(0, pos));
                auto value = line.substr(pos + 1);
                auto from = value.find_first_not_of(" \t\r\n");
                if (from == value.npos) return a * b;
                value = value.substr(from, value.find_last_not_of(" \t\r\n") + 1 - from);
                if (!strcasecmp(key.c_str(), "Content-Length")) t.length = value;
                if (!strcasecmp(key.c_str(), "Content-Range")) t.range = value;
                if (!strcasecmp(key.c_str(), "ETag")) t.tag = value;
                if (!strcasecmp(key.c_str(), "Content-Encoding")) t.encoding = value;
            }
            return a * b;
        } catch (...) {
            t.failure = std::current_exception();
            return 0;
        }
    }

    // Only touch a prefix once the final (post-redirect) response has a
    // matching range, or the server explicitly sends a fresh complete file.
    bool begin() {
        long status = 0;
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
        uint64_t size = 0;
        if (!Number(wide(length), size) ||
            (!encoding.empty() && strcasecmp(encoding.c_str(), "identity")))
            return false;
        if (status == 206) {
            if (!ValidTail(wide(range), saved.offset, saved.total, size) ||
                (!tag.empty() && tag != saved.tag))
                return false;
        } else if (status == 200 && size >= kMinBytes && range.empty()) {
            saved = {0, size, tag};
        } else return false;

        check(fs::space(files.part.parent_path()).available >= size + (32ULL << 20), "模型下载空间不足");
        if (!saved.offset) files.reset();
        fd = open(files.part.c_str(), O_WRONLY | O_NOFOLLOW | O_CLOEXEC |
                  (saved.offset ? 0 : O_CREAT | O_EXCL), 0600);
        struct stat st{};
        check(fd >= 0 && fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_nlink == 1 &&
              st.st_size >= static_cast<off_t>(saved.offset) &&
              lseek(fd, static_cast<off_t>(saved.offset), SEEK_SET) >= 0, "无法写入模型临时文件");
        if (!saved.offset && StrongETag(wide(tag)))
            write(files.meta, tag + "\n" + std::to_string(size) + "\n");
        return true;
    }

    static size_t body(char *ptr, size_t a, size_t b, void *ctx) noexcept {
        auto &t = *static_cast<Transfer *>(ctx);
        try {
            const size_t n = a * b;
            if ((t.fd < 0 && !t.begin()) || n > t.saved.total - t.saved.offset) {
                t.invalid = true;
                return 0;
            }
            for (size_t pos = 0; pos < n;) {
                auto count = ::write(t.fd, ptr + pos, n - pos);
                if (count < 0 && errno == EINTR) continue;
                check(count > 0, "写入模型失败，请检查空间和权限");
                pos += count;
            }
            t.saved.offset += n;
            t.progress.update(t.saved.offset, t.saved.total);
            return n;
        } catch (...) {
            t.failure = std::current_exception();
            return 0;
        }
    }

    Outcome fetch(const char *url) {
        progress.update(saved.offset, saved.total);
        string rangeHeader = "Range: bytes=" + std::to_string(saved.offset) + "-";
        string validator = "If-Range: " + saved.tag;
        char identity[] = "Accept-Encoding: identity";
        curl_slist last{validator.data(), nullptr};
        curl_slist first{rangeHeader.data(), &last};
        curl_slist headers{identity, saved.offset ? &first : nullptr};
        curl_easy_setopt(curl, CURLOPT_URL, url);
        curl_easy_setopt(curl, CURLOPT_USERAGENT, "WanxiangIME/Desktop");
        curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
        curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 8L);
#if LIBCURL_VERSION_NUM >= 0x075500
        curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "https");
        curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, "https");
#else
        curl_easy_setopt(curl, CURLOPT_PROTOCOLS, long(CURLPROTO_HTTPS));
        curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS, long(CURLPROTO_HTTPS));
#endif
        curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L);
        curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
        curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1L);
        curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 20L);
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, &headers);
        curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, header);
        curl_easy_setopt(curl, CURLOPT_HEADERDATA, this);
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, body);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, this);
        curl_easy_setopt(curl, CURLOPT_MAXFILESIZE_LARGE, static_cast<curl_off_t>(kMaxBytes));
        const auto code = curl_easy_perform(curl);
        if (failure) std::rethrow_exception(failure);
        long status = 0;
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
        if (invalid || status == 416) return Outcome::Invalid;
        if (status >= 400) return Outcome::Unavailable;
        if (code != CURLE_OK || fd < 0 || saved.offset != saved.total)
            return Outcome::Interrupted;
        check(fsync(fd) == 0, "无法保存模型文件");
        char signature[sizeof(magic)];
        if (!regular(files.part) || fs::file_size(files.part) != saved.total ||
            fs::hard_link_count(files.part) != 1 ||
            !std::ifstream(files.part, std::ios::binary).read(signature, sizeof(signature)) ||
            std::memcmp(signature, magic, sizeof(magic)))
            return Outcome::Invalid;
        return Outcome::Done;
    }
};

bool download(const char *url, const Partial &files, Progress &progress) {
    for (int attempt = 0; attempt < 2; ++attempt) {
        std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> curl(curl_easy_init(), curl_easy_cleanup);
        check(bool(curl), "无法建立下载连接");
        Transfer transfer(progress, files, curl.get());
        const bool resumed = transfer.saved.offset != 0;
        const auto outcome = transfer.fetch(url);
        if (outcome == Outcome::Done) return true;
        if (outcome == Outcome::Invalid) {
            files.reset();
            if (!resumed) break;
        } else if (!files.load().offset) {
            files.reset();
            break;
        } else if (outcome == Outcome::Unavailable) {
            break;
        }
        // Retry one interrupted transfer or restart after a stale range.
    }
    return false;
}
} // namespace
} // namespace wanxiang

extern "C" char *WXDownloadModel(const char *user, WXDownloadProgress report, void *context) {
    using namespace wanxiang;
    return result([&] {
        static const auto init = curl_global_init(CURL_GLOBAL_DEFAULT);
        check(init == CURLE_OK, "网络初始化失败");
        const auto root = fs::canonical(user);
        const auto target = root / filename;
        const auto cache = root / ".wanxiang-model-download";
        directory(cache);
        Lock lock(cache / "lock");
        regular(target);
        const Partial files[] = {{cache, "cnb"}, {cache, "github"}};
        const int first = files[1].load().offset > files[0].load().offset ? 1 : 0;
        Progress progress{report, context};
        for (int i : {first, 1 - first}) {
            if (!download(sources[i], files[i], progress)) continue;
            // Atomic replacement keeps the active mapping usable until redeploy.
            regular(target);
            fs::rename(files[i].part, target);
            std::error_code ec;
            for (const auto &file : files) {
                fs::remove(file.meta, ec);
                fs::remove(file.part, ec);
            }
            return string(R"({"downloaded":true})");
        }
        throw std::runtime_error("未能下载完整的 DLM 模型，重试时将从有效断点继续");
    });
}
