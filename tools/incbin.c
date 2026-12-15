/* Embeds INC_FILE as symbol INC_SYM (+ size_INC_SYM) using the PSP compiler's own
 * target flags, so the object always has the right CPU/ABI (unlike bin2o on new pspdev). */
#define INC_STR2(x) #x
#define INC_STR(x)  INC_STR2(x)

__asm__(
    ".section .rodata\n"
    ".balign 16\n"
    ".global " INC_STR(INC_SYM) "\n"
    INC_STR(INC_SYM) ":\n"
    ".incbin \"" INC_FILE "\"\n"
    INC_STR(INC_SYM) "_end:\n"
    ".balign 4\n"
    ".global size_" INC_STR(INC_SYM) "\n"
    "size_" INC_STR(INC_SYM) ":\n"
    ".word " INC_STR(INC_SYM) "_end - " INC_STR(INC_SYM) "\n"
    ".previous\n"
);