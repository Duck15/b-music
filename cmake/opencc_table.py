import gzip
import sys
from pathlib import Path

REGIONAL = "著衹粧敍枱糭衞簷痺睪"
KEPT = ("著作 著名 著稱 著者 著述 著錄 著書 巨著 鉅著 昭著 顯著 編著 論著 專著 譯著 遺著 拙著 卓著 土著 撰著 原著 "
        "見微知著 世界名著 文學名著 古典名著 四大名著 合著者").split()
PARTICLE = ("寫著名 刻著名 簽著名 叫著名 喊著名 念著名 唸著名 記著名 掛著名 帶著名 看著書 讀著書 翻著書 拿著書 捧著書 抱著書 背著書 "
            "看著作 寫著作 跟著作 做著作 忙著作 試著作").split()


def load(path, every=False):
    table = {}
    for line in Path(path).read_text(encoding="utf-8").splitlines():
        if not line or line.startswith("#") or "\t" not in line:
            continue
        key, values = line.split("\t", 1)
        values = values.split(" ")
        if not key or not values[0] or min(key + values[0]) < "\u0080":
            raise SystemExit("unexpected entry in " + str(path) + ": " + line)
        table[key] = values if every else values[0]
    return table


def convert(text, phrases, chars, longest=None):
    if longest is None:
        longest = max((len(key) for key in phrases), default=1)
    out = []
    at = 0
    while at < len(text):
        step = 1
        piece = chars.get(text[at], text[at])
        for size in range(min(longest, len(text) - at), 1, -1):
            found = phrases.get(text[at:at + size])
            if found is not None:
                step = size
                piece = found
                break
        out.append(piece)
        at += step
    return "".join(out)


def guard(phrases, chars, also=None):
    while True:
        longest = max(len(key) for key in phrases)
        added = {}
        for value in phrases.values():
            forms = {value}
            if also is not None:
                forms.add("".join(also.get(c, c) for c in value))
            for form in forms:
                if len(form) > 1 and form not in phrases and convert(form, phrases, chars, longest) != form:
                    added[form] = form
        if not added:
            return
        phrases.update(added)


def build(source):
    source = Path(source)
    to_traditional = (load(source / "STCharacters.txt"), load(source / "STPhrases.txt"))
    taiwan = (load(source / "TWVariants.txt"), {})
    to_simplified = (load(source / "TSCharacters.txt"), load(source / "TSPhrases.txt"))
    standard = {}
    for name in ("TWVariants.txt", "HKVariants.txt"):
        for key, values in load(source / name, True).items():
            for value in values:
                if value in REGIONAL:
                    standard[value] = key
    kept = {}
    for word in KEPT + PARTICLE:
        plain = convert(word, to_simplified[1], to_simplified[0])
        for form in (word, plain):
            kept[form] = form.replace("著", "着") if word in PARTICLE else form
    guard(to_traditional[1], to_traditional[0], taiwan[0])
    guard(to_simplified[1], to_simplified[0])
    return [to_traditional, taiwan, (standard, kept), to_simplified]


def section(chars, phrases):
    for key, value in chars.items():
        if len(key) != 1 or len(value) != 1:
            raise SystemExit("character entry is not one to one: " + key)
    text = "".join(key + chars[key] for key in sorted(chars) if chars[key] != key) + "\n"
    for key in sorted(phrases):
        value = phrases[key]
        if len(key) < 2 or len(key) > 26 or len(key) != len(value):
            raise SystemExit("phrase entry changes length: " + key)
        text += key + "".join(chr(97 + i) + value[i] for i in range(len(key)) if chars.get(key[i], key[i]) != value[i])
        text += "\n"
    return text + "\n"


def main():
    if len(sys.argv) != 3:
        raise SystemExit("usage: opencc_table.py <OpenCC data/dictionary folder> <output file>")
    text = "".join(section(chars, phrases) for chars, phrases in build(sys.argv[1]))
    Path(sys.argv[2]).write_bytes(gzip.compress(text.encode("utf-8"), 9, mtime=0))


if __name__ == "__main__":
    main()
