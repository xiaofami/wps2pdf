/* patch-qtfix5 —— libQt5GuiKso 的第五处崩溃补丁
 *
 * QSessionManager 构造函数中 platform_integration 为 NULL 时
 * 未判空直接解引用（0x11aef4）。为空则跳过 sessionManager 调用，
 * 把保存返回值的成员置 0。
 *
 * 必须在 patch-qtfix 1~4 之后运行。
 *
 * 用法: patch-qtfix5 <输入.so> <输出.so>
 */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define PATCH_AT  0x11aef4UL
#define RESUME    0x11af07UL
#define CAVE      0x5e9d80UL
#define CAVE_END  0x5ea2d0UL

#define EM_X86_64 62
#define ET_DYN    3
#define PT_LOAD   1
#define PF_X      1

static uint16_t rd16(const unsigned char *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t rd32(const unsigned char *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static uint64_t rd64(const unsigned char *p) {
    return (uint64_t)rd32(p) | ((uint64_t)rd32(p + 4) << 32);
}
static void wr32(unsigned char *p, uint32_t v) {
    int i;
    for (i = 0; i < 4; ++i) p[i] = (unsigned char)(v >> (8 * i));
}

int main(int argc, char **argv) {
    FILE *fp;
    long size;
    unsigned char *buf;
    uint64_t phoff, phnum, phentsize, filesz = 0;
    uint16_t e_type, e_machine;
    size_t i, ph = 0;
    unsigned char code[42];
    int32_t rel;
    int n;
    static const unsigned char expect[5] = { 0x48, 0x8b, 0x07, 0x4c, 0x89 };

    if (argc != 3) {
        fprintf(stderr, "用法: %s <输入.so> <输出.so>\n", argv[0]);
        return 2;
    }

    fp = fopen(argv[1], "rb");
    if (!fp) { perror("打开输入"); return 1; }
    fseek(fp, 0, SEEK_END);
    size = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (size <= 0) { fclose(fp); return 1; }
    buf = (unsigned char *)malloc((size_t)size);
    if (!buf) { fclose(fp); return 1; }
    if (fread(buf, 1, (size_t)size, fp) != (size_t)size) { fclose(fp); free(buf); return 1; }
    fclose(fp);

    if (size < 64 || memcmp(buf, "\x7f" "ELF", 4) != 0) {
        fprintf(stderr, "不是 ELF 文件\n");
        free(buf); return 1;
    }
    e_type = rd16(buf + 0x10);
    e_machine = rd16(buf + 0x12);
    phoff = rd64(buf + 0x20);
    phentsize = rd16(buf + 0x36);
    phnum = rd16(buf + 0x38);
    if (e_type != ET_DYN || e_machine != EM_X86_64 || phentsize < 56 ||
        phoff + phnum * phentsize > (uint64_t)size) {
        fprintf(stderr, "不支持的 ELF（需要 x86_64 共享库）\n");
        free(buf); return 1;
    }

    for (i = 0; i < phnum; ++i) {
        uint64_t o = phoff + i * phentsize;
        uint32_t type = rd32(buf + o);
        uint32_t flags = rd32(buf + o + 4);
        uint64_t off = rd64(buf + o + 8);
        uint64_t vaddr = rd64(buf + o + 16);
        if (type == PT_LOAD && off == 0 && vaddr == 0 && (flags & PF_X)) {
            ph = (size_t)o;
            filesz = rd64(buf + o + 32);
            break;
        }
    }
    if (!ph) { fprintf(stderr, "找不到可执行 LOAD 段\n"); free(buf); return 1; }

    if (buf[PATCH_AT] == 0xe9) {
        fprintf(stderr, "该库似乎已经打过第五处补丁\n");
        free(buf); return 1;
    }
    if (memcmp(buf + PATCH_AT, expect, sizeof(expect)) != 0) {
        fprintf(stderr, "版本不匹配：0x%lx 处指令与预期不符\n", (unsigned long)PATCH_AT);
        free(buf); return 1;
    }
    if (buf[0x12113e] != 0xe9 || buf[0x12116e] != 0xe9 ||
        buf[0x11d468] != 0xe9 || buf[0x11d4f1] != 0xe9) {
        fprintf(stderr, "请先打前四处补丁\n");
        free(buf); return 1;
    }
    if (filesz < CAVE_END) {
        fprintf(stderr, "LOAD 段未扩展（filesz=0x%lx）\n", (unsigned long)filesz);
        free(buf); return 1;
    }

    /*
     * 0:  test %rdi,%rdi
     * 3:  jz .null
     * 5:  mov (%rdi),%rax
     * 8:  mov %r15,%rsi
     * 11: mov %r14,%rdx
     * 14: call *0xe0(%rax)
     * 20: mov %rax,0x70(%r13)
     * 24: jmp RESUME
     * 29: .null: movq $0,0x70(%r13)
     * 37: jmp RESUME
     */
    {
        static const unsigned char tmpl[42] = {
            0x48, 0x85, 0xff,
            0x74, 0x18,
            0x48, 0x8b, 0x07,
            0x4c, 0x89, 0xfe,
            0x4c, 0x89, 0xf2,
            0xff, 0x90, 0xe0, 0x00, 0x00, 0x00,
            0x49, 0x89, 0x45, 0x70,
            0xe9, 0, 0, 0, 0,
            0x49, 0xc7, 0x45, 0x70, 0x00, 0x00, 0x00, 0x00,
            0xe9, 0, 0, 0, 0
        };
        memcpy(code, tmpl, sizeof(code));
    }
    rel = (int32_t)((int64_t)RESUME - (int64_t)(CAVE + 29));
    wr32(code + 25, (uint32_t)rel);
    rel = (int32_t)((int64_t)RESUME - (int64_t)(CAVE + 42));
    wr32(code + 38, (uint32_t)rel);
    memcpy(buf + CAVE, code, sizeof(code));

    rel = (int32_t)((int64_t)CAVE - (int64_t)(PATCH_AT + 5));
    buf[PATCH_AT] = 0xe9;
    wr32(buf + PATCH_AT + 1, (uint32_t)rel);

    fp = fopen(argv[2], "wb");
    if (!fp) { perror("打开输出"); free(buf); return 1; }
    n = fwrite(buf, 1, (size_t)size, fp) == (size_t)size;
    fclose(fp);
    free(buf);
    if (!n) { fprintf(stderr, "写入失败\n"); return 1; }

    printf("已打第五处补丁: %s -> %s\n", argv[1], argv[2]);
    printf("  代码洞 0x%lx，长度 %zu 字节\n", (unsigned long)CAVE, sizeof(code));
    return 0;
}
