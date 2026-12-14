#include "FontCatalog.h"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <system_error>
#include <thread>
#include <utility>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_MULTIPLE_MASTERS_H
#include FT_SFNT_NAMES_H
#include FT_TRUETYPE_IDS_H
#include FT_TRUETYPE_TABLES_H

namespace FontCatalog {

    namespace {
        constexpr int NAME_FAMILY = 1;
        constexpr int NAME_STYLE = 2;
        constexpr int NAME_WIDE_FAMILY = 16;
        constexpr int NAME_WIDE_STYLE = 17;
        constexpr int LANGUAGE_CHINESE = 0x0804;
        constexpr int LANGUAGE_ENGLISH = 0x0409;
        constexpr long FACE_LIMIT = 64;

        std::vector<Family> listed;
        std::vector<Family> scanned;
        std::mutex lock;
        std::thread worker;
        std::atomic<bool> finished{false};
        std::atomic<bool> stopping{false};
        bool started = false;
        bool taken = false;

        struct Joiner {
            ~Joiner() {
                stopping = true;
                if (worker.joinable()) {
                    worker.join();
                }
            }
        } joiner;

        std::vector<std::filesystem::path> folders() {
            std::vector<std::filesystem::path> out;
#if defined(_WIN32)
            wchar_t buffer[MAX_PATH];
            UINT length = GetWindowsDirectoryW(buffer, MAX_PATH);
            if (length > 0 && length < MAX_PATH) {
                out.push_back(std::filesystem::path(std::wstring(buffer, length)) / L"Fonts");
            }
            wchar_t local[MAX_PATH];
            DWORD got = GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH);
            if (got > 0 && got < MAX_PATH) {
                out.push_back(std::filesystem::path(std::wstring(local, got)) / L"Microsoft" / L"Windows" / L"Fonts");
            }
#else
            const char* home = std::getenv("HOME");
#if defined(__APPLE__)
            out.emplace_back("/System/Library/Fonts");
            out.emplace_back("/Library/Fonts");
            if (home != nullptr) {
                out.push_back(std::filesystem::path(home) / "Library" / "Fonts");
            }
#else
            out.emplace_back("/usr/share/fonts");
            out.emplace_back("/usr/local/share/fonts");
            if (home != nullptr) {
                out.push_back(std::filesystem::path(home) / ".local" / "share" / "fonts");
                out.push_back(std::filesystem::path(home) / ".fonts");
            }
#endif
#endif
            return out;
        }

        bool fontFile(const std::filesystem::path& path) {
            std::string extension = path.extension().string();
            for (char& c : extension) {
                if (c >= 'A' && c <= 'Z') {
                    c = (char) (c - 'A' + 'a');
                }
            }
            return extension == ".ttf" || extension == ".otf" || extension == ".ttc" || extension == ".otc";
        }

        unsigned long readAt(FT_Stream stream, unsigned long offset, unsigned char* buffer, unsigned long count) {
            std::ifstream* in = static_cast<std::ifstream*>(stream->descriptor.pointer);
            in->clear();
            in->seekg((std::streamoff) offset);
            if (count == 0) {
                return in->fail() ? 1UL : 0UL;
            }
            in->read((char*) buffer, (std::streamsize) count);
            return (unsigned long) in->gcount();
        }

        void append(std::string& out, char32_t c) {
            if (c < 0x80) {
                out.push_back((char) c);
            } else if (c < 0x800) {
                out.push_back((char) (0xC0 | (c >> 6)));
                out.push_back((char) (0x80 | (c & 0x3F)));
            } else if (c < 0x10000) {
                out.push_back((char) (0xE0 | (c >> 12)));
                out.push_back((char) (0x80 | ((c >> 6) & 0x3F)));
                out.push_back((char) (0x80 | (c & 0x3F)));
            } else {
                out.push_back((char) (0xF0 | (c >> 18)));
                out.push_back((char) (0x80 | ((c >> 12) & 0x3F)));
                out.push_back((char) (0x80 | ((c >> 6) & 0x3F)));
                out.push_back((char) (0x80 | (c & 0x3F)));
            }
        }

        std::string wideText(const FT_SfntName& name) {
            std::string out;
            for (FT_UInt i = 0; i + 1 < name.string_len; i += 2) {
                char32_t c = ((char32_t) name.string[i] << 8) | name.string[i + 1];
                if (c >= 0xD800 && c <= 0xDBFF && i + 3 < name.string_len) {
                    char32_t low = ((char32_t) name.string[i + 2] << 8) | name.string[i + 3];
                    if (low >= 0xDC00 && low <= 0xDFFF) {
                        c = 0x10000 + ((c - 0xD800) << 10) + (low - 0xDC00);
                        i += 2;
                    }
                }
                if (c != 0) {
                    append(out, c);
                }
            }
            return out;
        }

        std::string plainText(const FT_SfntName& name) {
            std::string out;
            for (FT_UInt i = 0; i < name.string_len; i++) {
                unsigned char c = name.string[i];
                if (c >= 0x20 && c < 0x7F) {
                    out.push_back((char) c);
                }
            }
            return out;
        }

        struct Named {
            std::string text;
            int rank = 0;
        };

        void consider(Named& best, const FT_SfntName& name) {
            int rank = 0;
            std::string text;
            if (name.platform_id == TT_PLATFORM_MICROSOFT &&
                (name.encoding_id == TT_MS_ID_UNICODE_CS || name.encoding_id == TT_MS_ID_UCS_4)) {
                rank = name.language_id == LANGUAGE_CHINESE ? 5 : name.language_id == LANGUAGE_ENGLISH ? 4 : 2;
                text = wideText(name);
            } else if (name.platform_id == TT_PLATFORM_APPLE_UNICODE) {
                rank = 3;
                text = wideText(name);
            } else if (name.platform_id == TT_PLATFORM_MACINTOSH && name.encoding_id == TT_MAC_ID_ROMAN) {
                rank = 1;
                text = plainText(name);
            }
            if (rank > best.rank && !text.empty()) {
                best.rank = rank;
                best.text = std::move(text);
            }
        }

        void latin(Named& best, const FT_SfntName& name, int rank) {
            if (name.platform_id != TT_PLATFORM_MICROSOFT || name.language_id != LANGUAGE_ENGLISH ||
                rank <= best.rank) {
                return;
            }
            std::string text = wideText(name);
            if (!text.empty()) {
                best.rank = rank;
                best.text = std::move(text);
            }
        }

        struct Names {
            Named plain;
            Named family;
            Named style;
            Named wideFamily;
            Named wideStyle;
            std::map<FT_UInt, Named> other;
        };

        Names namesOf(FT_Face face) {
            Names names;
            FT_UInt count = FT_Get_Sfnt_Name_Count(face);
            for (FT_UInt i = 0; i < count; i++) {
                FT_SfntName name;
                if (FT_Get_Sfnt_Name(face, i, &name) != 0 || name.string == nullptr) {
                    continue;
                }
                switch (name.name_id) {
                    case NAME_FAMILY:
                        consider(names.family, name);
                        latin(names.plain, name, 1);
                        break;
                    case NAME_STYLE: consider(names.style, name); break;
                    case NAME_WIDE_FAMILY:
                        consider(names.wideFamily, name);
                        latin(names.plain, name, 2);
                        break;
                    case NAME_WIDE_STYLE: consider(names.wideStyle, name); break;
                    default:
                        if (name.name_id >= 256) {
                            consider(names.other[name.name_id], name);
                        }
                        break;
                }
            }
            return names;
        }

        std::string lowered(const std::string& text) {
            std::string out = text;
            for (char& c : out) {
                if (c >= 'A' && c <= 'Z') {
                    c = (char) (c - 'A' + 'a');
                }
            }
            return out;
        }

        void describe(FT_Library library, FT_Face face, const std::string& file, int index,
                      std::map<std::string, Family>& found) {
            if (!FT_IS_SCALABLE(face) || FT_Select_Charmap(face, FT_ENCODING_UNICODE) != 0) {
                return;
            }
            if (FT_Get_Char_Index(face, 'a') == 0 && FT_Get_Char_Index(face, 0x4E00) == 0) {
                return;
            }
            Names names = namesOf(face);
            std::string family = !names.wideFamily.text.empty() ? names.wideFamily.text : names.family.text;
            std::string style = !names.wideStyle.text.empty() ? names.wideStyle.text : names.style.text;
            if (family.empty() && face->family_name != nullptr) {
                family = face->family_name;
            }
            if (style.empty() && face->style_name != nullptr) {
                style = face->style_name;
            }
            if (family.empty() || family[0] == '.') {
                return;
            }
            if (style.empty()) {
                style = "Regular";
            }
            bool italic = (face->style_flags & FT_STYLE_FLAG_ITALIC) != 0;
            int heft = (face->style_flags & FT_STYLE_FLAG_BOLD) != 0 ? 700 : 400;
            if (TT_OS2* table = static_cast<TT_OS2*>(FT_Get_Sfnt_Table(face, FT_SFNT_OS2))) {
                if (table->usWeightClass >= 1 && table->usWeightClass <= 1000) {
                    heft = table->usWeightClass;
                }
            }
            Family& entry = found[lowered(family)];
            if (entry.name.empty()) {
                entry.name = family;
            }
            if (entry.alias.empty() && !names.plain.text.empty() && names.plain.text != entry.name) {
                entry.alias = names.plain.text;
            }
            auto add = [&](const std::string& label, int weight, int weighs) {
                for (const Style& known : entry.styles) {
                    if (known.name == label) {
                        return;
                    }
                }
                Style item;
                item.name = label;
                item.file = file;
                item.face = index;
                item.weight = weight;
                item.heft = weighs;
                item.italic = italic;
                entry.styles.push_back(std::move(item));
            };
            FT_MM_Var* axes = nullptr;
            bool listedStyles = false;
            if (FT_HAS_MULTIPLE_MASTERS(face) && FT_Get_MM_Var(face, &axes) == 0 && axes != nullptr) {
                for (FT_UInt axis = 0; axis < axes->num_axis && !listedStyles; axis++) {
                    if (axes->axis[axis].tag != FT_MAKE_TAG('w', 'g', 'h', 't')) {
                        continue;
                    }
                    for (FT_UInt i = 0; i < axes->num_namedstyles; i++) {
                        bool plain = true;
                        for (FT_UInt rest = 0; rest < axes->num_axis; rest++) {
                            if (rest != axis && axes->namedstyle[i].coords[rest] != axes->axis[rest].def) {
                                plain = false;
                                break;
                            }
                        }
                        if (!plain) {
                            continue;
                        }
                        int weight = (int) (axes->namedstyle[i].coords[axis] / 65536);
                        FT_UInt id = axes->namedstyle[i].strid;
                        std::string text = id == NAME_STYLE ? names.style.text
                                : id == NAME_WIDE_STYLE     ? names.wideStyle.text
                                                            : std::string();
                        auto label = names.other.find(id);
                        if (text.empty() && label != names.other.end()) {
                            text = label->second.text;
                        }
                        if (text.empty()) {
                            text = weight == 400 ? std::string("Regular") : std::to_string(weight);
                        }
                        add(text, std::max(1, weight), weight);
                        listedStyles = true;
                    }
                }
                FT_Done_MM_Var(library, axes);
            }
            if (!listedStyles) {
                add(style, 0, heft);
            }
        }

        void scanFile(FT_Library library, const std::filesystem::path& path, std::map<std::string, Family>& found) {
            std::ifstream in(path, std::ios::binary);
            if (!in) {
                return;
            }
            in.seekg(0, std::ios::end);
            std::streamoff size = in.tellg();
            if (size < 100) {
                return;
            }
            FT_StreamRec stream = {};
            stream.size = (unsigned long) size;
            stream.descriptor.pointer = &in;
            stream.read = readAt;
            FT_Open_Args args = {};
            args.flags = FT_OPEN_STREAM;
            args.stream = &stream;
            std::u8string wide = path.u8string();
            std::string file(wide.begin(), wide.end());
            FT_Face face = nullptr;
            if (FT_Open_Face(library, &args, -1, &face) != 0) {
                return;
            }
            long faces = std::min(face->num_faces, FACE_LIMIT);
            FT_Done_Face(face);
            for (long i = 0; i < faces && !stopping; i++) {
                if (FT_Open_Face(library, &args, i, &face) != 0) {
                    continue;
                }
                describe(library, face, file, (int) i, found);
                FT_Done_Face(face);
            }
        }

        bool firstByteWide(const std::string& text) {
            return !text.empty() && ((unsigned char) text[0] & 0x80) != 0;
        }

        void scan() {
            FT_Library library = nullptr;
            std::map<std::string, Family> found;
            if (FT_Init_FreeType(&library) == 0) {
                std::set<std::string> seen;
                for (const std::filesystem::path& folder : folders()) {
                    std::error_code error;
                    std::filesystem::recursive_directory_iterator walk(
                            folder, std::filesystem::directory_options::skip_permission_denied, error);
                    std::filesystem::recursive_directory_iterator end;
                    while (!error && walk != end && !stopping) {
                        const std::filesystem::path& path = walk->path();
                        std::error_code status;
                        if (walk->is_regular_file(status) && fontFile(path)) {
                            std::u8string key = path.filename().u8string();
                            if (seen.insert(lowered(std::string(key.begin(), key.end()))).second) {
                                scanFile(library, path, found);
                            }
                        }
                        walk.increment(error);
                    }
                }
                FT_Done_FreeType(library);
            }
            std::vector<Family> out;
            out.reserve(found.size());
            for (auto& [key, family] : found) {
                std::stable_sort(family.styles.begin(), family.styles.end(), [](const Style& a, const Style& b) {
                    return a.italic != b.italic ? !a.italic : a.heft < b.heft;
                });
                out.push_back(std::move(family));
            }
            std::stable_sort(out.begin(), out.end(), [](const Family& a, const Family& b) {
                bool wideA = firstByteWide(a.name);
                bool wideB = firstByteWide(b.name);
                return wideA != wideB ? wideA : lowered(a.name) < lowered(b.name);
            });
            {
                std::lock_guard<std::mutex> guard(lock);
                scanned = std::move(out);
            }
            finished = true;
        }
    }

    void load() {
        if (started) {
            return;
        }
        started = true;
        worker = std::thread(scan);
    }

    bool ready() {
        if (!taken && finished) {
            std::lock_guard<std::mutex> guard(lock);
            listed = std::move(scanned);
            taken = true;
        }
        return taken;
    }

    const std::vector<Family>& families() {
        ready();
        return listed;
    }

    const Style* pick(const Family& family, int heft) {
        const Style* best = nullptr;
        int distance = 0;
        for (const Style& style : family.styles) {
            int away = std::abs(style.heft - heft) + (style.italic ? 2000 : 0);
            if (best == nullptr || away < distance) {
                best = &style;
                distance = away;
            }
        }
        return best;
    }}
