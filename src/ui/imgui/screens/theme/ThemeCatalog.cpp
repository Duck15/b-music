#include "ui/imgui/screens/theme/ThemeCatalog.h"

#include "app/system/AsyncTasks.h"
#include "app/system/Files.h"
#include "app/system/Notices.h"
#include "app/system/ProxyHttp.h"
#include "app/system/Text.h"
#include "app/system/Zip.h"
#include "ui/imgui/panel/UiImages.h"
#include "ui/imgui/screens/shell/Appearance.h"
#include "ui/imgui/screens/theme/ThemeAssets.h"
#include "ui/imgui/screens/theme/ThemePreview.h"
#include "ui/imgui/screens/theme/ThemeRuntime.h"
#include "ui/imgui/screens/theme/ThemeShaders.h"
#include "ui/imgui/screens/theme/ThemeStore.h"

#include <core/crypto/crypto.hpp>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <stdexcept>

namespace ThemeCatalog {

    namespace {
        const char* const BASE = "https://b-catalog.cubk.cn/";
        const char* const MARKER = ".catalog.json";
        constexpr std::uint64_t MAX_ENTRY = (std::uint64_t) 64 << 20;
        constexpr std::uint64_t MAX_PACKAGE = (std::uint64_t) 256 << 20;
        constexpr std::uint64_t MAX_INDEX = (std::uint64_t) 4 << 20;
        constexpr std::uint64_t MAX_PICTURE = (std::uint64_t) 16 << 20;
        const char* const ALLOWED[] = {".json", ".js",  ".png",  ".jpg", ".jpeg", ".ttf",
                                       ".otf",  ".ttc", ".glsl", ".txt", ".wav"};

        struct Job {
            std::atomic<float> progress{0.0f};
        };

        struct Slot {
            bool loading = false;
            bool failed = false;
            Picture picture;
        };

        Status state = Status::Idle;
        std::string failure;
        std::vector<Entry> list;
        std::map<std::string, std::string> installed;
        std::map<std::string, std::shared_ptr<Job>> working;
        std::map<std::string, Slot> slots;
        AsyncTasks tasks;
        AsyncTasks pictures;

        std::string absolute(const std::string& path) {
            if (path.rfind("https://", 0) == 0 || path.rfind("http://", 0) == 0) {
                return path;
            }
            return std::string(BASE) + path;
        }

        std::string text(const nlohmann::json& doc, const char* key) {
            auto it = doc.find(key);
            return it != doc.end() && it->is_string() ? it->get<std::string>() : std::string();
        }

        std::string lower(std::string value) {
            std::transform(value.begin(), value.end(), value.begin(),
                           [](unsigned char c) { return (char) std::tolower(c); });
            return value;
        }

        std::string randomHex() {
            std::random_device device;
            char out[16];
            std::snprintf(out, sizeof(out), "%08x", (unsigned) device());
            return out;
        }

        std::string fetch(const std::string& url, std::uint64_t limit, std::stop_token token,
                          const std::function<void(std::uint64_t, std::uint64_t)>& report = nullptr) {
            ProxyHttp::Response response = ProxyHttp::download(url, [&](std::uint64_t done, std::uint64_t total) {
                if (report) {
                    report(done, total);
                }
                return !token.stop_requested() && done <= limit;
            });
            if (token.stop_requested()) {
                throw std::runtime_error("已取消");
            }
            if (!response.reached || response.status != 200) {
                std::string reason = ProxyHttp::describe(response);
                throw std::runtime_error(reason.empty() ? "下载失败" : reason);
            }
            return std::move(response.body);
        }

        std::vector<Entry> parse(const std::string& body) {
            nlohmann::json doc = nlohmann::json::parse(body, nullptr, false);
            auto themes = doc.is_object() ? doc.find("themes") : doc.end();
            if (!doc.is_object() || themes == doc.end() || !themes->is_array()) {
                throw std::runtime_error("目录格式不对");
            }
            std::vector<Entry> out;
            for (const nlohmann::json& item : *themes) {
                if (!item.is_object()) {
                    continue;
                }
                Entry entry;
                entry.id = text(item, "id");
                auto package = item.find("package");
                if (!ThemeStore::validId(entry.id) || package == item.end() || !package->is_object()) {
                    continue;
                }
                entry.name = text(item, "name");
                entry.author = text(item, "author");
                entry.version = text(item, "version");
                entry.description = text(item, "description");
                entry.updated = text(item, "updated");
                entry.package = absolute(text(*package, "url"));
                entry.sha256 = lower(text(*package, "sha256"));
                auto size = package->find("size");
                entry.size = size != package->end() && size->is_number_unsigned() ? size->get<uint64_t>() : 0;
                if (std::string icon = text(item, "icon"); !icon.empty()) {
                    entry.icon = absolute(icon);
                }
                for (const char* key : {"previews", "requires"}) {
                    auto values = item.find(key);
                    if (values == item.end() || !values->is_array()) {
                        continue;
                    }
                    for (const nlohmann::json& value : *values) {
                        if (!value.is_string()) {
                            continue;
                        }
                        std::string string = value.get<std::string>();
                        if (key[0] == 'p') {
                            entry.previews.push_back(absolute(string));
                        } else {
                            entry.dependencies.push_back(string);
                        }
                    }
                }
                if (entry.name.empty()) {
                    entry.name = entry.id;
                }
                out.push_back(std::move(entry));
            }
            return out;
        }

        std::string markerOf(const std::string& id) {
            auto data = Files::read(ThemeStore::folder() / id / MARKER);
            if (!data) {
                return {};
            }
            nlohmann::json doc = nlohmann::json::parse(*data, nullptr, false);
            return doc.is_object() ? text(doc, "sha256") : std::string();
        }

        bool allowed(const std::string& relative) {
            std::string low = lower(relative);
            return std::any_of(std::begin(ALLOWED), std::end(ALLOWED), [&](const char* extension) {
                size_t length = std::strlen(extension);
                return low.size() > length && low.compare(low.size() - length, std::string::npos, extension) == 0;
            });
        }

        std::string relativeOf(const std::string& name, const std::string& prefix) {
            if (name.size() <= prefix.size() || name.compare(0, prefix.size(), prefix) != 0 || name.back() == '/') {
                return {};
            }
            std::string relative = name.substr(prefix.size());
            return Files::safeRelative(relative) && allowed(relative) ? relative : std::string();
        }

        std::string digestOf(const std::string& data) {
            return b_music_base_ncm::crypto::hex_encode(b_music_base_ncm::crypto::sha256_bytes(std::string_view(data)));
        }

        struct Scratch {
            std::filesystem::path archive;
            std::filesystem::path folder;

            ~Scratch() {
                std::error_code ec;
                std::filesystem::remove(archive, ec);
                std::filesystem::remove_all(folder, ec);
            }
        };

        void installOne(const Entry& entry, Job& job, std::stop_token token) {
            std::filesystem::path root = ThemeStore::folder();
            std::error_code ec;
            std::filesystem::create_directories(root, ec);
            job.progress = 0.0f;
            std::string body = fetch(entry.package, MAX_PACKAGE, token, [&](std::uint64_t done, std::uint64_t total) {
                std::uint64_t whole = entry.size > 0 ? entry.size : total;
                if (whole > 0) {
                    job.progress = std::min(1.0f, (float) done / (float) whole);
                }
            });
            if (!entry.sha256.empty() && digestOf(body) != entry.sha256) {
                throw std::runtime_error("主题包校验失败");
            }
            std::string tag = randomHex();
            Scratch scratch{root / (".catalog-" + tag + ".zip"), root / (".catalog-" + tag)};
            if (!Files::write(scratch.archive, body)) {
                throw std::runtime_error("无法写入主题文件夹");
            }
            body.clear();
            body.shrink_to_fit();
            auto zip = ZipReader::open(scratch.archive);
            auto names = zip ? zip->entries() : std::nullopt;
            if (!names) {
                throw std::runtime_error("主题包无法解压");
            }
            std::string prefix = entry.id + "/";
            bool hasTheme = false;
            for (const ZipReader::Entry& item : *names) {
                if (token.stop_requested()) {
                    throw std::runtime_error("已取消");
                }
                if (item.directory || item.size > MAX_ENTRY) {
                    continue;
                }
                std::string relative = relativeOf(item.name, prefix);
                if (relative.empty()) {
                    continue;
                }
                std::filesystem::path out = scratch.folder / Text::toPath(relative);
                if (!Files::inside(scratch.folder, out)) {
                    throw std::runtime_error("主题包内容不完整");
                }
                std::filesystem::create_directories(out.parent_path(), ec);
                if (!zip->extract(item.name, out)) {
                    throw std::runtime_error("主题包无法解压");
                }
                hasTheme = hasTheme || relative == "theme.json";
            }
            if (!hasTheme) {
                throw std::runtime_error("主题包内容不完整");
            }
            nlohmann::json marker = {{"sha256", entry.sha256}, {"version", entry.version}};
            if (!Files::write(scratch.folder / MARKER, marker.dump(1))) {
                throw std::runtime_error("无法写入主题文件夹");
            }
            std::filesystem::path target = root / entry.id;
            std::filesystem::remove_all(target, ec);
            std::filesystem::rename(scratch.folder, target, ec);
            if (ec) {
                throw std::runtime_error("无法替换主题文件夹");
            }
            job.progress = 1.0f;
        }

        void collect(const std::string& id, std::vector<Entry>& order, std::set<std::string>& seen) {
            if (!seen.insert(id).second) {
                return;
            }
            const Entry* entry = find(id);
            if (entry == nullptr) {
                return;
            }
            for (const std::string& parent : entry->dependencies) {
                collect(parent, order, seen);
            }
            order.push_back(*entry);
        }

        void reloadCurrent() {
            ThemeStore::rescan();
            ThemePreview::forget();
            ThemeShaders::reset();
            ThemeAssets::reset();
            ThemeRuntime::reload();
        }
    }

    void refresh() {
        if (state == Status::Loading) {
            return;
        }
        state = Status::Loading;
        failure.clear();
        tasks.run(
                [](std::stop_token token) -> AsyncTasks::Continuation {
                    std::vector<Entry> parsed = parse(fetch(std::string(BASE) + "index.json", MAX_INDEX, token));
                    std::map<std::string, std::string> markers;
                    for (const Entry& entry : parsed) {
                        markers[entry.id] = markerOf(entry.id);
                    }
                    return [parsed = std::move(parsed), markers = std::move(markers)]() mutable {
                        list = std::move(parsed);
                        installed = std::move(markers);
                        state = Status::Ready;
                        ThemeStore::rescan();
                    };
                },
                [](const std::string& message) -> AsyncTasks::Continuation {
                    return [message] {
                        failure = message;
                        state = Status::Failed;
                    };
                });
    }

    void poll() {
        tasks.poll();
        pictures.poll();
    }

    void shutdown() {
        tasks.stop();
        pictures.stop();
    }

    Status status() {
        return state;
    }

    const std::string& error() {
        return failure;
    }

    const std::vector<Entry>& entries() {
        return list;
    }

    const Entry* find(const std::string& id) {
        for (const Entry& entry : list) {
            if (entry.id == id) {
                return &entry;
            }
        }
        return nullptr;
    }

    Local local(const Entry& entry) {
        const ThemeStore::Entry* found = ThemeStore::find(entry.id);
        if (found == nullptr || found->builtIn) {
            return Local::Missing;
        }
        auto marker = installed.find(entry.id);
        if (!found->zip.empty() || marker == installed.end() || marker->second.empty()) {
            return Local::Unknown;
        }
        return marker->second == entry.sha256 ? Local::Current : Local::Outdated;
    }

    bool busy(const std::string& id) {
        return working.count(id) != 0;
    }

    bool installing() {
        return !working.empty();
    }

    float progress(const std::string& id) {
        auto it = working.find(id);
        return it != working.end() ? it->second->progress.load() : 0.0f;
    }

    void install(const std::string& id, bool apply) {
        const Entry* found = find(id);
        if (busy(id) || found == nullptr) {
            return;
        }
        std::vector<Entry> order;
        std::set<std::string> seen;
        collect(id, order, seen);
        auto job = std::make_shared<Job>();
        working[id] = job;
        bool update = local(*found) != Local::Missing;
        std::string name = found->name;
        tasks.run(
                [order, job, id, apply, update, name](std::stop_token token) -> AsyncTasks::Continuation {
                    std::vector<std::pair<std::string, std::string>> done;
                    for (const Entry& each : order) {
                        installOne(each, *job, token);
                        done.emplace_back(each.id, each.sha256);
                    }
                    return [done, id, apply, update, name] {
                        for (const auto& [theme, sha] : done) {
                            installed[theme] = sha;
                        }
                        working.erase(id);
                        ThemeStore::rescan();
                        ThemePreview::forget();
                        if (apply && ThemeRuntime::current() != id) {
                            Appearance::setTheme(id);
                        } else if (ThemeRuntime::current() == id) {
                            reloadCurrent();
                        }
                        Notices::add(Notices::Kind::Done,
                                     (update          ? "已更新主题 "
                                              : apply ? "已应用主题 "
                                                      : "已下载主题 ") +
                                             name,
                                     3000);
                    };
                },
                [id](const std::string& message) -> AsyncTasks::Continuation {
                    return [id, message] {
                        working.erase(id);
                        ThemeStore::rescan();
                        Notices::add(Notices::Kind::Failed, "下载主题失败：" + message, 5000);
                    };
                });
    }

    const Picture* picture(const std::string& url) {
        if (url.empty()) {
            return nullptr;
        }
        auto [it, fresh] = slots.try_emplace(url);
        if (fresh) {
            it->second.loading = true;
            pictures.run(
                    [url](std::stop_token token) -> AsyncTasks::Continuation {
                        std::string body = fetch(url, MAX_PICTURE, token);
                        return [url, body = std::move(body)] {
                            Slot& slot = slots[url];
                            slot.loading = false;
                            int width = 0;
                            int height = 0;
                            slot.picture.texture = UiImages::uploadEncoded((const unsigned char*) body.data(),
                                                                           (int) body.size(), &width, &height);
                            slot.picture.width = width;
                            slot.picture.height = height;
                            slot.failed = slot.picture.texture == 0;
                        };
                    },
                    [url](const std::string&) -> AsyncTasks::Continuation {
                        return [url] {
                            Slot& slot = slots[url];
                            slot.loading = false;
                            slot.failed = true;
                        };
                    });
        }
        return it->second.picture.texture != 0 ? &it->second.picture : nullptr;
    }
}
