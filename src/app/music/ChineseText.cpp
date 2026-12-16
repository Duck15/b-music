#include "app/music/ChineseText.h"
#include "app/music/ChineseTable.h"

#include <core/crypto/crypto.hpp>

#include <cstdint>
#include <span>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace ChineseText {

    namespace {
        constexpr char32_t RAW = 0x110000;
        constexpr char32_t FLOOR[] = {0, 0x80, 0x800, 0x10000};

        struct Phrase {
            std::uint32_t at = 0;
            std::uint16_t size = 0;
            std::uint16_t edits = 0;
        };

        struct Range {
            std::uint32_t first = 0;
            std::uint32_t count = 0;
        };

        struct Table {
            std::unordered_map<char32_t, char32_t> chars;
            std::unordered_map<char32_t, Range> heads;
            std::vector<Phrase> phrases;
        };

        constexpr size_t TO_TRADITIONAL = 0;
        constexpr size_t TO_SIMPLIFIED = 2;
        constexpr size_t STAGES = 2;

        std::u32string pool;
        Table tables[4];
        bool loaded = false;

        std::u32string decode(std::string_view text) {
            std::u32string out;
            out.reserve(text.size());
            size_t at = 0;
            while (at < text.size()) {
                unsigned char lead = (unsigned char) text[at];
                size_t extra = lead < 0x80 ? 0 : (lead & 0xE0) == 0xC0 ? 1 : (lead & 0xF0) == 0xE0 ? 2 : 3;
                char32_t code = lead < 0x80 ? lead : lead & (0x3F >> extra);
                bool valid = lead < 0x80 || (lead >= 0xC2 && lead <= 0xF4 && at + extra < text.size());
                for (size_t i = 1; valid && i <= extra; i++) {
                    unsigned char next = (unsigned char) text[at + i];
                    valid = (next & 0xC0) == 0x80;
                    code = (code << 6) | (next & 0x3F);
                }
                if (!valid || code >= RAW || code < FLOOR[extra]) {
                    out.push_back(RAW + lead);
                    at++;
                    continue;
                }
                out.push_back(code);
                at += extra + 1;
            }
            return out;
        }

        void encode(char32_t code, std::string& out) {
            if (code >= RAW) {
                out += (char) (code - RAW);
            } else if (code < 0x80) {
                out += (char) code;
            } else if (code < 0x800) {
                out += (char) (0xC0 | (code >> 6));
                out += (char) (0x80 | (code & 0x3F));
            } else if (code < 0x10000) {
                out += (char) (0xE0 | (code >> 12));
                out += (char) (0x80 | ((code >> 6) & 0x3F));
                out += (char) (0x80 | (code & 0x3F));
            } else {
                out += (char) (0xF0 | (code >> 18));
                out += (char) (0x80 | ((code >> 12) & 0x3F));
                out += (char) (0x80 | ((code >> 6) & 0x3F));
                out += (char) (0x80 | (code & 0x3F));
            }
        }

        size_t read(Table& table, size_t at) {
            while (at + 1 < pool.size() && pool[at] != U'\n') {
                table.chars[pool[at]] = pool[at + 1];
                at += 2;
            }
            at++;
            while (at < pool.size() && pool[at] != U'\n') {
                Phrase phrase;
                phrase.at = (std::uint32_t) at;
                while (at < pool.size() && pool[at] >= 0x80) {
                    at++;
                }
                phrase.size = (std::uint16_t) (at - phrase.at);
                while (at + 1 < pool.size() && pool[at] != U'\n') {
                    phrase.edits++;
                    at += 2;
                }
                at++;
                Range& range = table.heads[pool[phrase.at]];
                if (range.count == 0) {
                    range.first = (std::uint32_t) table.phrases.size();
                }
                range.count++;
                table.phrases.push_back(phrase);
            }
            return at + 1;
        }

        void load() {
            if (loaded) {
                return;
            }
            loaded = true;
            auto bytes = b_music_base_ncm::crypto::gzip_decompress(
                    std::span<const std::uint8_t>(ChineseTable::data, ChineseTable::dataSize));
            if (!bytes) {
                return;
            }
            pool = decode(std::string_view((const char*) bytes->data(), bytes->size()));
            size_t at = 0;
            for (Table& table : tables) {
                at = read(table, at);
            }
        }

        const Phrase* match(const Table& table, const std::u32string& text, size_t at) {
            auto head = table.heads.find(text[at]);
            if (head == table.heads.end()) {
                return nullptr;
            }
            const Phrase* best = nullptr;
            size_t left = text.size() - at;
            for (std::uint32_t i = 0; i < head->second.count; i++) {
                const Phrase& phrase = table.phrases[head->second.first + i];
                if (phrase.size > left || (best != nullptr && phrase.size <= best->size)) {
                    continue;
                }
                if (text.compare(at, phrase.size, pool, phrase.at, phrase.size) == 0) {
                    best = &phrase;
                }
            }
            return best;
        }

        std::u32string convert(const std::u32string& source, const Table& table) {
            std::u32string piece;
            std::u32string out;
            out.reserve(source.size());
            size_t at = 0;
            while (at < source.size()) {
                const Phrase* phrase = match(table, source, at);
                size_t step = phrase != nullptr ? phrase->size : 1;
                piece.assign(source, at, step);
                for (char32_t& code : piece) {
                    auto mapped = table.chars.find(code);
                    if (mapped != table.chars.end()) {
                        code = mapped->second;
                    }
                }
                for (size_t i = 0; phrase != nullptr && i < phrase->edits; i++) {
                    size_t edit = phrase->at + phrase->size + i * 2;
                    size_t index = pool[edit] - U'a';
                    if (index < piece.size()) {
                        piece[index] = pool[edit + 1];
                    }
                }
                out += piece;
                at += step;
            }
            return out;
        }

        bool plain(const std::string& text) {
            for (unsigned char c : text) {
                if (c >= 0xE0) {
                    return false;
                }
            }
            return true;
        }

        std::string run(const std::string& text, size_t first) {
            if (plain(text)) {
                return text;
            }
            load();
            std::u32string codes = decode(text);
            for (size_t stage = 0; stage < STAGES; stage++) {
                codes = convert(codes, tables[first + stage]);
            }
            std::string out;
            out.reserve(text.size());
            for (char32_t code : codes) {
                encode(code, out);
            }
            return out;
        }
    }

    std::string simplified(const std::string& text) {
        return run(text, TO_SIMPLIFIED);
    }

    std::string traditional(const std::string& text) {
        return run(text, TO_TRADITIONAL);
    }
}
