/**
 * @file test_main.c
 * @brief 环形缓冲区全面功能测试
 *
 * 编译：
 *   gcc -std=c11 -Wall -Wextra -Werror -o test_ringbuf test_main.c ring_buffer.c
 *
 * 运行：
 *   ./test_ringbuf
 *
 * 预期输出：
 *   [PASS] / [FAIL] 逐项报告，最后输出汇总统计。
 *   全部通过时返回 0，有失败返回 1。
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "ring_buffer.h"

/* ============================================================================
 * 测试基础设施
 * ==========================================================================*/

#define TEST_CAPACITY 16U  /* 为方便手工验证回绕，选用小容量 */

static int  g_total   = 0;  /* 总测试数 */
static int  g_passed  = 0;  /* 通过数   */

/**
 * @brief 测试断言宏
 *
 * 条件成立记 PASS，否则记 FAIL 并打印行号。
 */
#define TEST_ASSERT(cond, fmt, ...)                                         \
    do {                                                                    \
        g_total++;                                                          \
        if (cond) {                                                         \
            g_passed++;                                                     \
            printf("[PASS] %-55s  line:%3d\n", fmt, __LINE__);              \
        } else {                                                            \
            printf("[FAIL] %-55s  line:%3d\n", fmt, __LINE__);              \
            printf("       info: " fmt "\n", ##__VA_ARGS__);                \
        }                                                                   \
    } while (0)

/**
 * @brief 比较两段内存是否相等并返回 0/1
 */
static int mem_eq(const uint8_t *a, const uint8_t *b, size_t len)
{
    return (memcmp(a, b, len) == 0) ? 1 : 0;
}

/* ============================================================================
 * 测试用例分类
 * ==========================================================================*/

/* ------------------------------------------------------------------
 * 1. init / reset 基本测试
 * ------------------------------------------------------------------*/
static void test_init_reset(void)
{
    printf("\n=== [1/8] rb_init / rb_reset ===\n");

    ring_buffer_t rb;
    uint8_t       mem[TEST_CAPACITY];

    /* 正常初始化 */
    TEST_ASSERT(rb_init(&rb, mem, TEST_CAPACITY) == RB_STATUS_OK,
                "rb_init: normal init");

    TEST_ASSERT(rb.buffer   == mem,               "rb_init: buffer pointer");
    TEST_ASSERT(rb.capacity == TEST_CAPACITY,      "rb_init: capacity");
    TEST_ASSERT(rb.head     == 0U,                 "rb_init: head = 0");
    TEST_ASSERT(rb.tail     == 0U,                 "rb_init: tail = 0");
    TEST_ASSERT(rb.count    == 0U,                 "rb_init: count = 0");

    /* 复位 */
    rb.count = 5U;  /* 人为制造非零状态 */
    TEST_ASSERT(rb_reset(&rb) == RB_STATUS_OK,     "rb_reset: normal reset");
    TEST_ASSERT(rb.count == 0U,                    "rb_reset: count cleared");

    /* 参数无效 */
    TEST_ASSERT(rb_init(NULL, mem, TEST_CAPACITY) == RB_STATUS_INVALID_ARG,
                "rb_init: rb == NULL");
    TEST_ASSERT(rb_init(&rb, NULL, TEST_CAPACITY) == RB_STATUS_INVALID_ARG,
                "rb_init: memory == NULL");
    TEST_ASSERT(rb_init(&rb, mem, 0U) == RB_STATUS_INVALID_ARG,
                "rb_init: size == 0");
    TEST_ASSERT(rb_reset(NULL) == RB_STATUS_INVALID_ARG,
                "rb_reset: rb == NULL");
}

/* ------------------------------------------------------------------
 * 2. push / pop 单字节功能及回绕
 * ------------------------------------------------------------------*/
static void test_push_pop(void)
{
    printf("\n=== [2/8] rb_push / rb_pop ===\n");

    ring_buffer_t rb;
    uint8_t       mem[TEST_CAPACITY];
    rb_init(&rb, mem, TEST_CAPACITY);

    uint8_t val;
    size_t  i;

    /* ----- 2.1 基本写入读出 ---------------------------------------------*/
    for (i = 0; i < TEST_CAPACITY; i++) {
        TEST_ASSERT(rb_push(&rb, (uint8_t)(i + 1)) == RB_STATUS_OK,
                    "rb_push: byte %zu", i);
    }

    /* 此时应满 */
    TEST_ASSERT(rb_is_full(&rb) == 1,              "rb_is_full: after filling");

    /* 再推应拒绝 */
    TEST_ASSERT(rb_push(&rb, 0xFF) == RB_STATUS_FULL,
                "rb_push: full buffer rejected");

    /* 全部读出 */
    for (i = 0; i < TEST_CAPACITY; i++) {
        TEST_ASSERT(rb_pop(&rb, &val) == RB_STATUS_OK
                    && val == (uint8_t)(i + 1),
                    "rb_pop: byte %zu = %u", i, (unsigned)val);
    }

    TEST_ASSERT(rb_is_empty(&rb) == 1,
                "rb_is_empty: after draining");
    TEST_ASSERT(rb_pop(&rb, &val) == RB_STATUS_EMPTY,
                "rb_pop: empty buffer rejected");

    /* ----- 2.2 回绕测试 ------------------------------------------------*/
    /* 先写 8 个字节 */
    for (i = 0; i < 8; i++)
        rb_push(&rb, (uint8_t)(i + 10));

    /* 读走 4 个 */
    for (i = 0; i < 4; i++)
        rb_pop(&rb, &val);

    /* 此时 head = 8, tail = 4，再写满会触发回绕 */
    for (i = 0; i < 12; i++)
        rb_push(&rb, (uint8_t)(i + 20));

    TEST_ASSERT(rb_is_full(&rb) == 1,
                "rb_push: wrap-around fill to full");

    /*
     * 已写数据顺序（从 tail 开始）：
     *   原本剩下的 4 个: 14, 15, 16, 17
     *   后写的 12 个:    20, 21, ..., 31
     *   = 共 16 字节
     */
    uint8_t expected[TEST_CAPACITY] = {
        14, 15, 16, 17,
        20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31
    };
    for (i = 0; i < TEST_CAPACITY; i++) {
        rb_pop(&rb, &val);
        TEST_ASSERT(val == expected[i],
                    "rb_pop: wrap-around seq byte %zu = %u, expected %u",
                    i, (unsigned)val, (unsigned)expected[i]);
    }

    /* ----- 2.3 参数校验 -------------------------------------------------*/
    TEST_ASSERT(rb_push(NULL, 0xAA) == RB_STATUS_INVALID_ARG,
                "rb_push: rb == NULL");
    TEST_ASSERT(rb_pop(NULL, &val)  == RB_STATUS_INVALID_ARG,
                "rb_pop: rb == NULL");
    TEST_ASSERT(rb_pop(&rb, NULL)  == RB_STATUS_INVALID_ARG,
                "rb_pop: value == NULL");
}

/* ------------------------------------------------------------------
 * 3. peek 测试
 * ------------------------------------------------------------------*/
static void test_peek(void)
{
    printf("\n=== [3/8] rb_peek ===\n");

    ring_buffer_t rb;
    uint8_t       mem[TEST_CAPACITY];
    rb_init(&rb, mem, TEST_CAPACITY);

    uint8_t val;

    /* 空缓冲区 peek */
    TEST_ASSERT(rb_peek(&rb, 0U, &val) == RB_STATUS_NO_DATA,
                "rb_peek: empty buffer");

    /* 写入数据 */
    rb_push(&rb, 0xA0);
    rb_push(&rb, 0xB0);
    rb_push(&rb, 0xC0);

    /* offset = 0 读第一字节 */
    TEST_ASSERT(rb_peek(&rb, 0U, &val) == RB_STATUS_OK && val == 0xA0,
                "rb_peek: offset 0 = 0xA0");
    /* 读完后不应移除，再 peek 依然相同 */
    TEST_ASSERT(rb_peek(&rb, 0U, &val) == RB_STATUS_OK && val == 0xA0,
                "rb_peek: offset 0 again = 0xA0");

    /* offset = 2 读第三字节 */
    TEST_ASSERT(rb_peek(&rb, 2U, &val) == RB_STATUS_OK && val == 0xC0,
                "rb_peek: offset 2 = 0xC0");

    /* offset 越界 */
    TEST_ASSERT(rb_peek(&rb, 3U, &val) == RB_STATUS_NO_DATA,
                "rb_peek: offset >= count");

    /* pop 后再 peek */
    rb_pop(&rb, &val);  /* 移除 0xA0 */
    TEST_ASSERT(rb_peek(&rb, 0U, &val) == RB_STATUS_OK && val == 0xB0,
                "rb_peek: after pop, offset 0 = 0xB0");

    /* 参数校验 */
    TEST_ASSERT(rb_peek(NULL, 0U, &val) == RB_STATUS_INVALID_ARG,
                "rb_peek: rb == NULL");
    TEST_ASSERT(rb_peek(&rb, 0U, NULL)  == RB_STATUS_INVALID_ARG,
                "rb_peek: value == NULL");
}

/* ------------------------------------------------------------------
 * 4. 批量 write 测试（含回绕、部分写入）
 * ------------------------------------------------------------------*/
static void test_bulk_write(void)
{
    printf("\n=== [4/8] rb_write ===\n");

    ring_buffer_t rb;
    uint8_t       mem[TEST_CAPACITY];
    uint8_t       src[32];
    size_t        written;
    size_t        i;
    rb_init(&rb, mem, TEST_CAPACITY);

    /* ----- 4.1 基本批量写入 ---------------------------------------------*/
    for (i = 0; i < 10; i++) src[i] = (uint8_t)(i + 100);
    TEST_ASSERT(rb_write(&rb, src, 10, &written) == RB_STATUS_OK,
                "rb_write: 10 bytes, expect RB_STATUS_OK");
    TEST_ASSERT(written == 10, "rb_write: 10 bytes written = %zu", written);

    /* ----- 4.2 部分写入（总容量 16，已有 10，还剩 6）------------------*/
    for (i = 0; i < 10; i++) src[i] = (uint8_t)(i + 200);
    TEST_ASSERT(rb_write(&rb, src, 10, &written) == RB_STATUS_NO_SPACE,
                "rb_write: partial, expect RB_STATUS_NO_SPACE");
    TEST_ASSERT(written == 6, "rb_write: partial written = %zu, expected 6",
                written);

    /* 验证实际写入的 10 + 6 = 16，缓冲区满 */
    TEST_ASSERT(rb_is_full(&rb) == 1, "rb_write: buffer full after partial");

    /* ----- 4.3 完整回绕写入 ---------------------------------------------*/
    rb_reset(&rb);

    /* 先写 12 字节 -> head = 12 */
    for (i = 0; i < 12; i++) src[i] = (uint8_t)(i + 10);
    rb_write(&rb, src, 12, NULL);

    /* 读走 8 字节 -> tail = 8, head = 12, count = 4 */
    uint8_t dummy[8];
    rb_read(&rb, dummy, 8, NULL);

    /* 再写 12 字节，会触发回绕（head=12, 剩余空间=12, 写入量=12）*/
    for (i = 0; i < 12; i++) src[i] = (uint8_t)(i + 50);
    TEST_ASSERT(rb_write(&rb, src, 12, &written) == RB_STATUS_OK,
                "rb_write: wrap-around 12 bytes");
    TEST_ASSERT(written == 12,
                "rb_write: wrap-around written = %zu", written);

    /* 验证全部顺序 */
    uint8_t expected[16] = {
        18, 19, 20, 21,     /* 第一次写入的剩余 4 字节 */
        50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61  /* 第二次写入 12 字节 */
    };
    uint8_t buf[16];
    size_t  nread;
    rb_read(&rb, buf, 16, &nread);
    TEST_ASSERT(nread == 16 && mem_eq(buf, expected, 16),
                "rb_write: wrap-around data correctness");

    /* ----- 4.4 参数校验 -------------------------------------------------*/
    rb_reset(&rb);

    TEST_ASSERT(rb_write(NULL,  src, 1, &written) == RB_STATUS_INVALID_ARG,
                "rb_write: rb == NULL");
    TEST_ASSERT(rb_write(&rb,  NULL, 1, &written) == RB_STATUS_INVALID_ARG,
                "rb_write: data == NULL");
    /* 满时写入 */
    for (i = 0; i < TEST_CAPACITY; i++) rb_push(&rb, (uint8_t)i);
    TEST_ASSERT(rb_write(&rb, src, 1, NULL) == RB_STATUS_FULL,
                "rb_write: buffer full");
    /* 零长度写入 */
    rb_reset(&rb);
    TEST_ASSERT(rb_write(&rb, src, 0, NULL) == RB_STATUS_OK,
                "rb_write: length = 0");
    /* written 为 NULL 时不应崩溃 */
    TEST_ASSERT(rb_write(&rb, src, 5, NULL) == RB_STATUS_OK,
                "rb_write: written == NULL");
}

/* ------------------------------------------------------------------
 * 5. 批量 read 测试（含回绕、部分读出）
 * ------------------------------------------------------------------*/
static void test_bulk_read(void)
{
    printf("\n=== [5/8] rb_read ===\n");

    ring_buffer_t rb;
    uint8_t       mem[TEST_CAPACITY];
    uint8_t       src[TEST_CAPACITY];
    uint8_t       dst[32];
    size_t        nread;
    size_t        i;

    /* 先填充 1..16 */
    for (i = 0; i < TEST_CAPACITY; i++) src[i] = (uint8_t)(i + 1);
    rb_init(&rb, mem, TEST_CAPACITY);
    rb_write(&rb, src, TEST_CAPACITY, NULL);

    /* ----- 5.1 基本批量读出 ---------------------------------------------*/
    memset(dst, 0, sizeof(dst));
    TEST_ASSERT(rb_read(&rb, dst, 10, &nread) == RB_STATUS_OK,
                "rb_read: 10 bytes, expect RB_STATUS_OK");
    TEST_ASSERT(nread == 10 && mem_eq(dst, src, 10),
                "rb_read: 10 bytes correctness");

    /* ----- 5.2 部分读出 ------------------------------------------------*/
    memset(dst, 0, sizeof(dst));
    TEST_ASSERT(rb_read(&rb, dst, 10, &nread) == RB_STATUS_NO_DATA,
                "rb_read: partial, expect RB_STATUS_NO_DATA");
    TEST_ASSERT(nread == 6,
                "rb_read: partial nread = %zu, expected 6", nread);
    /* 对应 src[10..15] */
    TEST_ASSERT(mem_eq(dst, &src[10], 6),
                "rb_read: partial data correctness");

    /* 缓冲区应空 */
    TEST_ASSERT(rb_is_empty(&rb) == 1,
                "rb_read: buffer empty after draining");

    /* ----- 5.3 回绕读出 ------------------------------------------------*/
    rb_reset(&rb);

    /* 写入 12 字节，读出 8 字节制造 tail != 0 */
    for (i = 0; i < 12; i++) src[i] = (uint8_t)(i + 1);
    rb_write(&rb, src, 12, NULL);
    rb_read(&rb, dst, 8, NULL);      /* 读走 1..8，tail = 8 */

    /* 再写入 12 字节触发 head 回绕 */
    for (i = 0; i < 12; i++) src[i] = (uint8_t)(i + 50);
    rb_write(&rb, src, 12, NULL);    /* 现在数据从 tail=8 开始回绕到 buffer 开头 */

    /* 整体读出 16 字节应触发回绕读取 */
    memset(dst, 0, sizeof(dst));
    rb_read(&rb, dst, 16, &nread);
    uint8_t expected[16] = {
        9, 10, 11, 12,          /* 第一次写入的残余 */
        50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61
    };
    TEST_ASSERT(nread == 16 && mem_eq(dst, expected, 16),
                "rb_read: wrap-around read correctness");

    /* ----- 5.4 参数校验 -------------------------------------------------*/
    rb_reset(&rb);
    TEST_ASSERT(rb_read(NULL,  dst, 1, &nread) == RB_STATUS_INVALID_ARG,
                "rb_read: rb == NULL");
    TEST_ASSERT(rb_read(&rb,  NULL, 1, &nread) == RB_STATUS_INVALID_ARG,
                "rb_read: data == NULL");
    TEST_ASSERT(rb_read(&rb,  dst, 0, NULL)    == RB_STATUS_OK,
                "rb_read: length = 0");
    TEST_ASSERT(rb_read(&rb,  dst, 1, NULL)    == RB_STATUS_EMPTY,
                "rb_read: empty buffer");
}

/* ------------------------------------------------------------------
 * 6. 状态查询函数测试
 * ------------------------------------------------------------------*/
static void test_status_queries(void)
{
    printf("\n=== [6/8] 状态查询 ===\n");

    ring_buffer_t rb;
    uint8_t       mem[TEST_CAPACITY];
    rb_init(&rb, mem, TEST_CAPACITY);

    /* 初始状态 */
    TEST_ASSERT(rb_size(&rb)       == 0U,           "rb_size: after init = 0");
    TEST_ASSERT(rb_capacity(&rb)   == TEST_CAPACITY, "rb_capacity: correct");
    TEST_ASSERT(rb_free_space(&rb) == TEST_CAPACITY, "rb_free_space: full empty");
    TEST_ASSERT(rb_is_empty(&rb)   == 1,            "rb_is_empty: after init");
    TEST_ASSERT(rb_is_full(&rb)    == 0,            "rb_is_full: after init");

    /* 写入半满 */
    size_t half = TEST_CAPACITY / 2;
    for (size_t i = 0; i < half; i++) rb_push(&rb, (uint8_t)i);
    TEST_ASSERT(rb_size(&rb)       == half,          "rb_size: half full = %zu", half);
    TEST_ASSERT(rb_free_space(&rb) == TEST_CAPACITY - half,
                 "rb_free_space: half = %zu", TEST_CAPACITY - half);
    TEST_ASSERT(rb_is_empty(&rb)   == 0,            "rb_is_empty: half full");
    TEST_ASSERT(rb_is_full(&rb)    == 0,            "rb_is_full: half full");

    /* 写满 */
    for (size_t i = half; i < TEST_CAPACITY; i++) rb_push(&rb, (uint8_t)i);
    TEST_ASSERT(rb_size(&rb)       == TEST_CAPACITY, "rb_size: full");
    TEST_ASSERT(rb_free_space(&rb) == 0U,            "rb_free_space: full = 0");
    TEST_ASSERT(rb_is_full(&rb)    == 1,             "rb_is_full: full");
    TEST_ASSERT(rb_is_empty(&rb)   == 0,             "rb_is_empty: full");

    /* NULL 输入 */
    TEST_ASSERT(rb_size(NULL)       == 0U, "rb_size: rb == NULL");
    TEST_ASSERT(rb_capacity(NULL)   == 0U, "rb_capacity: rb == NULL");
    TEST_ASSERT(rb_free_space(NULL) == 0U, "rb_free_space: rb == NULL");
    TEST_ASSERT(rb_is_empty(NULL)   == 1,  "rb_is_empty: rb == NULL");
    TEST_ASSERT(rb_is_full(NULL)    == 0,  "rb_is_full: rb == NULL");
    /* 未初始化的句柄 */
    ring_buffer_t bad;
    memset(&bad, 0, sizeof(bad));
    TEST_ASSERT(rb_size(&bad)       == 0U, "rb_size: uninitialized");
    TEST_ASSERT(rb_free_space(&bad) == 0U, "rb_free_space: uninitialized");
    TEST_ASSERT(rb_is_empty(&bad)   == 1,  "rb_is_empty: uninitialized");
    TEST_ASSERT(rb_is_full(&bad)    == 0,  "rb_is_full: uninitialized");
}

/* ------------------------------------------------------------------
 * 7. 边界用例 + 容量为 1 的极端情况
 * ------------------------------------------------------------------*/
static void test_edge_cases(void)
{
    printf("\n=== [7/8] 边界用例 ===\n");

    ring_buffer_t rb;
    uint8_t       mem_small[1];
    uint8_t       val;
    size_t        n;

    /* ----- 7.1 容量为 1 --------------------------------------------------*/
    TEST_ASSERT(rb_init(&rb, mem_small, 1) == RB_STATUS_OK,
                "edge: capacity = 1 init");

    /* push / pop */
    TEST_ASSERT(rb_push(&rb, 0x42) == RB_STATUS_OK,
                "edge: capacity=1 push");
    TEST_ASSERT(rb_is_full(&rb) == 1,
                "edge: capacity=1 full");
    TEST_ASSERT(rb_push(&rb, 0xFF) == RB_STATUS_FULL,
                "edge: capacity=1 push rejected");

    TEST_ASSERT(rb_pop(&rb, &val) == RB_STATUS_OK && val == 0x42,
                "edge: capacity=1 pop");
    TEST_ASSERT(rb_is_empty(&rb) == 1,
                "edge: capacity=1 empty");

    /* 批量 write / read */
    uint8_t d = 0x99;
    TEST_ASSERT(rb_write(&rb, &d, 1, NULL) == RB_STATUS_OK,
                "edge: capacity=1 bulk write");
    d = 0;
    TEST_ASSERT(rb_read(&rb, &d, 1, NULL) == RB_STATUS_OK && d == 0x99,
                "edge: capacity=1 bulk read");

    /* ----- 7.2 容量为 0 的初始化 ----------------------------------------*/
    uint8_t mem_big[8];
    TEST_ASSERT(rb_init(&rb, mem_big, 0) == RB_STATUS_INVALID_ARG,
                "edge: capacity = 0 init rejected");

    /* ----- 7.3 超大量写入读取（压测游标回绕）---------------------------*/
    rb_init(&rb, mem_big, 8);
    uint8_t pattern[256];
    for (size_t i = 0; i < 256; i++) pattern[i] = (uint8_t)i;

    /* 循环 32 次满写满读，每次写 8 字节再读 8 字节 */
    for (int round = 0; round < 32; round++) {
        /* 每次写入不同的数据，避免缓存一致性的误判 */
        for (size_t i = 0; i < 8; i++)
            pattern[i] = (uint8_t)(round * 8 + i);

        rb_write(&rb, pattern, 8, &n);
        TEST_ASSERT(n == 8,
                    "edge: stress round %d write %zu", round, n);

        uint8_t tmp[8];
        rb_read(&rb, tmp, 8, &n);
        TEST_ASSERT(n == 8 && mem_eq(tmp, pattern, 8),
                    "edge: stress round %d data", round);

        TEST_ASSERT(rb_is_empty(&rb) == 1,
                    "edge: stress round %d empty after drain", round);
    }
}

/* ------------------------------------------------------------------
 * 8. 混合操作：写-读-写-读交错
 * ------------------------------------------------------------------*/
static void test_mixed_ops(void)
{
    printf("\n=== [8/8] 混合操作 ===\n");

    ring_buffer_t rb;
    uint8_t       mem[TEST_CAPACITY];
    rb_init(&rb, mem, TEST_CAPACITY);

    uint8_t val;

    /*
     * 序列：
     *   push A, push B, pop -> A, push C, pop -> B, pop -> C, push D
     *   最终应仅剩 D
     */
    TEST_ASSERT(rb_push(&rb, 0x01) == RB_STATUS_OK, "mixed: push A");
    TEST_ASSERT(rb_push(&rb, 0x02) == RB_STATUS_OK, "mixed: push B");
    TEST_ASSERT(rb_pop(&rb, &val)  == RB_STATUS_OK && val == 0x01, "mixed: pop A");
    TEST_ASSERT(rb_push(&rb, 0x03) == RB_STATUS_OK, "mixed: push C");
    TEST_ASSERT(rb_pop(&rb, &val)  == RB_STATUS_OK && val == 0x02, "mixed: pop B");
    TEST_ASSERT(rb_pop(&rb, &val)  == RB_STATUS_OK && val == 0x03, "mixed: pop C");
    TEST_ASSERT(rb_push(&rb, 0x04) == RB_STATUS_OK, "mixed: push D");
    TEST_ASSERT(rb_pop(&rb, &val)  == RB_STATUS_OK && val == 0x04, "mixed: pop D");
    TEST_ASSERT(rb_is_empty(&rb)   == 1,            "mixed: empty after sequence");

    /*
     * 批量混合：
     *   write 12, read 4, write 10 (触发部分写入), read 16
     */
    uint8_t buf1[12];
    uint8_t buf2[10];
    for (size_t i = 0; i < 12; i++) buf1[i] = (uint8_t)(i + 10);
    for (size_t i = 0; i < 10; i++) buf2[i] = (uint8_t)(i + 30);

    size_t written, nread;
    uint8_t out[16];

    TEST_ASSERT(rb_write(&rb, buf1, 12, &written) == RB_STATUS_OK,
                "mixed: bulk write 12");
    TEST_ASSERT(written == 12, "mixed: bulk written = %zu", written);

    /* 读 4 字节：count=8, free=8 */
    TEST_ASSERT(rb_read(&rb, out, 4, &nread) == RB_STATUS_OK
                && nread == 4 && mem_eq(out, buf1, 4),
                "mixed: bulk read 4");

    /* 写 10 字节：free=8，只能写入 8 字节 */
    TEST_ASSERT(rb_write(&rb, buf2, 10, &written) == RB_STATUS_NO_SPACE,
                "mixed: partial write expect NO_SPACE");
    TEST_ASSERT(written == 8, "mixed: partial written = %zu, expect 8",
                written);

    /* 读出全部 16 字节 */
    TEST_ASSERT(rb_read(&rb, out, 16, &nread) == RB_STATUS_OK && nread == 16,
                "mixed: final read 16");
    /* 期望数据：buf1[4..11] (8 字节) + buf2[0..7] (8 字节) */
    uint8_t expect[16];
    memcpy(&expect[0],   &buf1[4], 8);
    memcpy(&expect[8],   buf2,     8);
    TEST_ASSERT(mem_eq(out, expect, 16), "mixed: final data correctness");
}

/* ============================================================================
 * 主函数
 * ==========================================================================*/

int main(void)
{
    printf("========================================\n");
    printf("  环形缓冲区单元测试\n");
    printf("  缓冲区容量 = %u 字节\n", TEST_CAPACITY);
    printf("========================================\n");

    test_init_reset();
    test_push_pop();
    test_peek();
    test_bulk_write();
    test_bulk_read();
    test_status_queries();
    test_edge_cases();
    test_mixed_ops();

    /* 汇总 */
    printf("\n========================================\n");
    printf("  %d / %d 测试通过", g_passed, g_total);
    if (g_passed == g_total) {
        printf("  [全部通过]\n");
    } else {
        printf("  [%d 个失败]\n", g_total - g_passed);
    }
    printf("========================================\n");

    return (g_passed == g_total) ? 0 : 1;
}
