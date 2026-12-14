// onyxloader: передача керування .nro і повернення з нього.

// onyxEnter(entries, thread, entry): чистий стек, виклик точки входу програми.
// Коли програма завершиться (libnx повертається за адресою з x30), зберегти результат і вирішити, що далі (onyxNext).
.section .text.onyxEnter, "ax", %progbits
.align 2
.global onyxEnter
.type   onyxEnter, %function
onyxEnter:
    adrp x8, __stack_top
    ldr  x8, [x8, #:lo12:__stack_top]
    mov  sp, x8
    blr  x2
    adrp x1, g_lastRet
    str  w0, [x1, #:lo12:g_lastRet]
    adrp x8, __stack_top
    ldr  x8, [x8, #:lo12:__stack_top]
    mov  sp, x8
    b    onyxNext

// Винятки процесу ядро шле сюди. Поки працює програма — віддаємо їх її власному обробнику (точка входу .nro
// розрізняє виклик за аргументами); інакше — назад ядру.
.section .text.__libnx_exception_entry, "ax", %progbits
.align 2
.global __libnx_exception_entry
.type   __libnx_exception_entry, %function
__libnx_exception_entry:
    adrp x7, g_nroAddr
    ldr  x7, [x7, #:lo12:g_nroAddr]
    cbz  x7, 1f
    br   x7
1:
    mov  w0, #0xf801
    svc  0x28
