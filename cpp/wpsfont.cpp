// wpsfont —— 字体嵌入许可位检查
// 用法:
//   wpsfont check <字体文件>   受限返回 1，可嵌入返回 0
//   wpsfont list  <字体文件>   输出 family<TAB>许可位
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <string>
#include <vector>

static uint16_t rd16(const unsigned char *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static uint32_t rd32(const unsigned char *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | p[3];
}

struct Face {
    size_t sfnt;       // sfnt 头偏移
    size_t os2;        // OS/2 表偏移（0 表示没有）
    uint16_t fsType;
    std::vector<std::string> families;
};

static bool readFile(const char *path, std::vector<unsigned char> &buf) {
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n <= 0) { fclose(f); return false; }
    buf.resize((size_t)n);
    size_t got = fread(buf.data(), 1, buf.size(), f);
    fclose(f);
    return got == buf.size();
}

static std::string utf16beToUtf8(const unsigned char *p, size_t len) {
    std::string out;
    for (size_t i = 0; i + 1 < len; i += 2) {
        uint32_t c = (p[i] << 8) | p[i + 1];
        if (c < 0x80) out += (char)c;
        else if (c < 0x800) {
            out += (char)(0xC0 | (c >> 6));
            out += (char)(0x80 | (c & 0x3F));
        } else {
            out += (char)(0xE0 | (c >> 12));
            out += (char)(0x80 | ((c >> 6) & 0x3F));
            out += (char)(0x80 | (c & 0x3F));
        }
    }
    return out;
}

static void parseFace(const std::vector<unsigned char> &b, size_t base, Face &face) {
    face.sfnt = base;
    face.os2 = 0;
    face.fsType = 0;
    if (base + 12 > b.size()) return;
    uint16_t numTables = rd16(&b[base + 4]);
    if (base + 12 + (size_t)numTables * 16 > b.size()) return;
    for (uint16_t i = 0; i < numTables; ++i) {
        const unsigned char *rec = &b[base + 12 + (size_t)i * 16];
        uint32_t tag = rd32(rec);
        uint32_t off = rd32(rec + 8);
        uint32_t len = rd32(rec + 12);
        if (off + len > b.size()) continue;
        if (tag == 0x4F532F32) { // 'OS/2'
            face.os2 = off;
            if (len >= 10) face.fsType = rd16(&b[off + 8]);
        } else if (tag == 0x6E616D65) { // 'name'
            if (len < 6) continue;
            uint16_t count = rd16(&b[off + 2]);
            uint16_t strOff = rd16(&b[off + 4]);
            for (uint16_t j = 0; j < count; ++j) {
                const unsigned char *n = &b[off + 6 + (size_t)j * 12];
                if ((size_t)(n - b.data()) + 12 > b.size()) break;
                uint16_t platform = rd16(n);
                uint16_t nameID = rd16(n + 6);
                uint16_t length = rd16(n + 8);
                uint16_t offset = rd16(n + 10);
                if (nameID != 1 && nameID != 16) continue;
                size_t sp = off + strOff + offset;
                if (sp + length > b.size()) continue;
                std::string s = (platform == 3)
                    ? utf16beToUtf8(&b[sp], length)
                    : std::string((const char *)&b[sp], length);
                if (!s.empty()) face.families.push_back(s);
            }
        }
    }
}

static bool parseAll(const std::vector<unsigned char> &b, std::vector<Face> &faces) {
    if (b.size() < 12) return false;
    if (b[0] == 't' && b[1] == 't' && b[2] == 'c' && b[3] == 'f') {
        uint32_t num = rd32(&b[8]);
        if (num == 0 || num > 1000 || 12 + (size_t)num * 4 > b.size()) return false;
        for (uint32_t i = 0; i < num; ++i) {
            size_t off = rd32(&b[12 + i * 4]);
            if (off >= b.size()) continue;
            Face f;
            parseFace(b, off, f);
            faces.push_back(f);
        }
        return !faces.empty();
    }
    Face f;
    parseFace(b, 0, f);
    faces.push_back(f);
    return true;
}

int main(int argc, char **argv) {
    if (argc < 3) {
        fprintf(stderr, "用法: %s check|list <字体>\n", argv[0]);
        return 2;
    }
    std::string cmd = argv[1];
    std::vector<unsigned char> buf;
    if (!readFile(argv[2], buf)) {
        fprintf(stderr, "读不了 %s\n", argv[2]);
        return 2;
    }
    std::vector<Face> faces;
    if (!parseAll(buf, faces)) {
        fprintf(stderr, "不是可识别的字体文件: %s\n", argv[2]);
        return 2;
    }

    if (cmd == "check") {
        for (const Face &f : faces)
            if (f.fsType & 0x0202) return 1;
        return 0;
    }
    if (cmd == "list") {
        for (const Face &f : faces) {
            std::string fam;
            for (const std::string &s : f.families) {
                if (!fam.empty()) fam += "; ";
                fam += s;
            }
            printf("%s\t0x%04x\n", fam.empty() ? "?" : fam.c_str(), f.fsType);
        }
        return 0;
    }

    fprintf(stderr, "未知命令 %s\n", cmd.c_str());
    return 2;
}
