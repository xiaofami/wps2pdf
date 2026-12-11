/* patch-corekso —— 给 WPS 的 libQt5CoreKso.so 打崩溃补丁
 *
 * QCoreApplicationPrivate::init() 在 platform_integration 创建
 * eventDispatcher 失败后没有判空，直接解引用（偏移 0x25ff5e）。
 * 本工具在该处加入 NULL 检查：为空时跳过 moveToThread/setParent，
 * 继续后续初始化，而不是崩溃。
 *
 * 用法: patch-corekso <输入.so> <输出.so>
 */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define JUMP_AT   0x25ff57UL   /* mov (%rbx),%rdi */
#define NOP_END   0x25ff6dUL
#define RESUME1   0x25feceUL   /* dispatcher 有效且内部字段非空 */
#define RESUME2   0x25ff6dUL   /* dispatcher 有效，走 moveToThread */
#define RESUME3   0x25fed2UL   /* dispatcher 为空，跳过 moveToThread */
#define CAVE_LIMIT 0x582480UL  /* 下一个 LOAD 的文件偏移 */
#define EXT       0x100UL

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
static void wr64(unsigned char *p, uint64_t v) {
    int i;
    for (i = 0; i < 8; ++i) p[i] = (unsigned char)(v >> (8 * i));
}

int main(int argc, char **argv) {
    FILE *fp;
    long size;
    unsigned char *buf;
    uint64_t phoff, phnum, phentsize, filesz = 0, memsz = 0, cave;
    uint16_t e_type, e_machine;
    size_t i, ph = 0;
    unsigned char code[45];
    int32_t rel;
    int n;
    static const unsigned char expect[22] = {
        0x48, 0x8b, 0x3b,                   /* mov (%rbx),%rdi */
        0x49, 0x8b, 0x47, 0x38,             /* mov 0x38(%r15),%rax */
        0x48, 0x8b, 0x4f, 0x08,             /* mov 0x8(%rdi),%rcx */
        0x48, 0x83, 0x79, 0x10, 0x00,       /* cmpq $0,0x10(%rcx) */
        0x0f, 0x85, 0x61, 0xff, 0xff, 0xff  /* jne 0x25fece */
    };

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
            memsz = rd64(buf + o + 40);
            break;
        }
    }
    if (!ph) { fprintf(stderr, "找不到可执行 LOAD 段\n"); free(buf); return 1; }

    if (buf[JUMP_AT] == 0xe9) {
        fprintf(stderr, "该库似乎已经打过补丁\n");
        free(buf); return 1;
    }
    if (memcmp(buf + JUMP_AT, expect, sizeof(expect)) != 0) {
        fprintf(stderr, "版本不匹配：0x%lx 处指令与预期不符\n", (unsigned long)JUMP_AT);
        free(buf); return 1;
    }

    cave = filesz;
    if (cave + sizeof(code) > CAVE_LIMIT || cave + EXT > CAVE_LIMIT) {
        fprintf(stderr, "空隙不足: cave=0x%lx\n", (unsigned long)cave);
        free(buf); return 1;
    }
    if (cave + sizeof(code) > (uint64_t)size) {
        fprintf(stderr, "文件长度不足\n");
        free(buf); return 1;
    }

    /*
     * 0:  mov (%rbx),%rdi
     * 3:  test %rdi,%rdi
     * 6:  jz  +0x18            -> .null
     * 8:  mov 0x38(%r15),%rax
     * 12: mov 0x8(%rdi),%rcx
     * 16: cmpq $0,0x10(%rcx)
     * 21: jne RESUME1
     * 27: jmp RESUME2
     * 32: .null: mov 0x38(%r15),%rax
     * 36: mov %rdi,0x48(%rax)
     * 40: jmp RESUME3
     */
    {
        static const unsigned char tmpl[45] = {
            0x48, 0x8b, 0x3b,
            0x48, 0x85, 0xff,
            0x74, 0x18,
            0x49, 0x8b, 0x47, 0x38,
            0x48, 0x8b, 0x4f, 0x08,
            0x48, 0x83, 0x79, 0x10, 0x00,
            0x0f, 0x85, 0, 0, 0, 0,
            0xe9, 0, 0, 0, 0,
            0x49, 0x8b, 0x47, 0x38,
            0x48, 0x89, 0x78, 0x48,
            0xe9, 0, 0, 0, 0
        };
        memcpy(code, tmpl, sizeof(code));
    }
    rel = (int32_t)((int64_t)RESUME1 - (int64_t)(cave + 27));
    wr32(code + 23, (uint32_t)rel);
    rel = (int32_t)((int64_t)RESUME2 - (int64_t)(cave + 32));
    wr32(code + 28, (uint32_t)rel);
    rel = (int32_t)((int64_t)RESUME3 - (int64_t)(cave + 45));
    wr32(code + 41, (uint32_t)rel);
    memcpy(buf + cave, code, sizeof(code));

    /* 原位置改成 jmp，剩余字节填 nop */
    rel = (int32_t)((int64_t)cave - (int64_t)(JUMP_AT + 5));
    buf[JUMP_AT] = 0xe9;
    wr32(buf + JUMP_AT + 1, (uint32_t)rel);
    memset(buf + JUMP_AT + 5, 0x90, (size_t)(NOP_END - (JUMP_AT + 5)));

    wr64(buf + ph + 32, filesz + EXT);
    wr64(buf + ph + 40, memsz + EXT);

    fp = fopen(argv[2], "wb");
    if (!fp) { perror("打开输出"); free(buf); return 1; }
    n = fwrite(buf, 1, (size_t)size, fp) == (size_t)size;
    fclose(fp);
    free(buf);
    if (!n) { fprintf(stderr, "写入失败\n"); return 1; }

    printf("已打补丁: %s -> %s\n", argv[1], argv[2]);
    printf("  补丁位于 0x%lx，长度 %zu 字节\n", (unsigned long)cave, sizeof(code));
    return 0;
}
