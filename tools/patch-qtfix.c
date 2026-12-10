/* patch-qtfix —— 给 WPS 的 libQt5GuiKso.so 打崩溃补丁
 *
 * createEventDispatcher 在 platform_integration 为 NULL 时会空指针崩溃。
 * 本工具把该函数的尾部搬到 .text 后的对齐空隙，加 NULL 检查，
 * 原位置改成 jmp。
 *
 * 用法: patch-qtfix <输入.so> <输出.so>
 */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define JUMP_AT     0x12113eUL   /* mov (%rdi),%rax */
#define NOP_END     0x12114eUL   /* pop %rbx */
#define EVENT_DISP  0x5fa158UL   /* QCoreApplicationPrivate::eventDispatcher */
#define EXT         0x600UL
#define CAVE_LIMIT  0x5ea420UL   /* 下一个 LOAD 的文件偏移 */

#define EM_X86_64   62
#define ET_DYN      3
#define PT_LOAD     1
#define PF_X        1

static uint16_t rd16(const unsigned char *p) {
    return (uint16_t)(p[0] | (p[1] << 8));
}
static uint32_t rd32(const unsigned char *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static uint64_t rd64(const unsigned char *p) {
    return (uint64_t)rd32(p) | ((uint64_t)rd32(p + 4) << 32);
}
static void wr64(unsigned char *p, uint64_t v) {
    int i;
    for (i = 0; i < 8; ++i) p[i] = (unsigned char)(v >> (8 * i));
}
static void wr32(unsigned char *p, uint32_t v) {
    int i;
    for (i = 0; i < 4; ++i) p[i] = (unsigned char)(v >> (8 * i));
}

int main(int argc, char **argv) {
    FILE *fp;
    long size;
    unsigned char *buf;
    uint64_t phoff, phnum, phentsize;
    uint16_t e_type, e_machine;
    size_t i, ph = 0;
    uint64_t filesz = 0, memsz = 0, cave;
    unsigned char code[27];
    int32_t rel;
    int n;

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
    if (fread(buf, 1, (size_t)size, fp) != (size_t)size) {
        fclose(fp); free(buf); return 1;
    }
    fclose(fp);

    if (size < 64 || memcmp(buf, "\x7f""ELF", 4) != 0) {
        fprintf(stderr, "不是 ELF 文件\n");
        free(buf); return 1;
    }
    e_type = rd16(buf + 0x10);
    e_machine = rd16(buf + 0x12);
    phoff = rd64(buf + 0x20);
    phentsize = rd16(buf + 0x36);
    phnum = rd16(buf + 0x38);
    if (e_type != ET_DYN || e_machine != EM_X86_64 ||
        phentsize < 56 || phoff + phnum * phentsize > (uint64_t)size) {
        fprintf(stderr, "不支持的 ELF（需要 x86_64 共享库）\n");
        free(buf); return 1;
    }

    /* 找第一个可执行 LOAD（vaddr=0, offset=0） */
    for (i = 0; i < phnum; ++i) {
        uint64_t o = phoff + i * phentsize;
        uint32_t type = rd32(buf + o);
        uint32_t flags = rd32(buf + o + 4);
        uint64_t off = rd64(buf + o + 8);
        uint64_t vaddr = rd64(buf + o + 16);
        if (type == PT_LOAD && off == 0 && vaddr == 0 && (flags & PF_X)) {
            ph = (size_t)o;
            filesz = rd64(buf + o + 32);
            memsz = rd64(buf + o + 40);
            break;
        }
    }
    if (!ph) { fprintf(stderr, "找不到可执行 LOAD 段\n"); free(buf); return 1; }

    cave = filesz;
    if (cave + EXT > CAVE_LIMIT) {
        fprintf(stderr, "空隙不足: cave=0x%lx\n", (unsigned long)cave);
        free(buf); return 1;
    }
    if (cave + 27 > (uint64_t)size) {
        fprintf(stderr, "文件长度不足\n");
        free(buf); return 1;
    }
    /* 已打过补丁则拒绝重复执行 */
    if (buf[JUMP_AT] == 0xe9) {
        fprintf(stderr, "该库似乎已经打过补丁\n");
        free(buf); return 1;
    }
    /* 原指令必须是 mov (%rdi),%rax，否则版本不匹配 */
    if (buf[JUMP_AT + 0] != 0x48 || buf[JUMP_AT + 1] != 0x8b ||
        buf[JUMP_AT + 2] != 0x07) {
        fprintf(stderr,
                "版本不匹配：偏移 0x%lx 处的指令不是预期的 mov (%%rdi),%%rax\n"
                "本补丁仅适用于 WPS 12.8.2 的 libQt5GuiKso.so.5.12.12\n",
                (unsigned long)JUMP_AT);
        free(buf); return 1;
    }

    /* test rdi,rdi ; jz fail ; mov (%rdi),%rax ; call *0x58(%rax) ; jmp store
     * fail: xor eax,eax
     * store: mov eventDispatcher(%rip),%rcx ; mov %rax,(%rcx) ; pop rbx ; ret */
    {
        static const unsigned char tmpl[27] = {
            0x48, 0x85, 0xff,
            0x74, 0x08,
            0x48, 0x8b, 0x07,
            0xff, 0x50, 0x58,
            0xeb, 0x02,
            0x31, 0xc0,
            0x48, 0x8b, 0x0d, 0, 0, 0, 0,
            0x48, 0x89, 0x01,
            0x5b, 0xc3
        };
        memcpy(code, tmpl, sizeof(code));
    }
    rel = (int32_t)((int64_t)EVENT_DISP - (int64_t)(cave + 15 + 7));
    wr32(code + 18, (uint32_t)rel);
    memcpy(buf + cave, code, sizeof(code));

    /* 原位置 jmp + nop */
    rel = (int32_t)((int64_t)cave - (int64_t)(JUMP_AT + 5));
    buf[JUMP_AT] = 0xe9;
    wr32(buf + JUMP_AT + 1, (uint32_t)rel);
    memset(buf + JUMP_AT + 5, 0x90, (size_t)(NOP_END - (JUMP_AT + 5) + 1));

    /* 扩展 LOAD */
    wr64(buf + ph + 32, filesz + EXT);
    wr64(buf + ph + 40, memsz + EXT);

    fp = fopen(argv[2], "wb");
    if (!fp) { perror("打开输出"); free(buf); return 1; }
    n = fwrite(buf, 1, (size_t)size, fp) == (size_t)size;
    fclose(fp);
    free(buf);
    if (!n) { fprintf(stderr, "写入失败\n"); return 1; }

    printf("已打补丁: %s -> %s\n", argv[1], argv[2]);
    printf("  补丁位于 0x%lx，长度 27 字节\n", (unsigned long)cave);
    return 0;
}
