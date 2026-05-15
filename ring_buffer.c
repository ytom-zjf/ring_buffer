/**
 * @file ring_buffer.c
 * @brief 环形缓冲区库实现
 *
 * 核心设计：
 * - 采用 head（写游标）、tail（读游标）、count（有效计数）三变量方案
 * - count 字段用于区分"空"与"满"：当 count == 0 时空，count == capacity 时满
 * - 批量读写时自动处理内存回绕拷贝，对外呈现连续数据流语义
 *
 * 使用约定：
 * - head 指向下一个待写入的位置
 * - tail 指向下一个待读出的位置
 * - count 取值范围始终为 [0, capacity]
 * - 所有索引运算均显式处理 capacity 回绕，为便于移植全部采用手工条件判断
 */
#include "ring_buffer.h"

#include <string.h>   /* memcpy */

/* ============================================================================
 * 内部工具函数
 * ==========================================================================*/

/**
 * @brief 在环形空间上将索引向前推进 step 步，并自动回绕
 *
 * 等价于 (index + step) % capacity，但用条件分支替代取模运算。
 * 在多数嵌入式平台上此方式比取模更快，且避免了除法指令。
 *
 * @param index    当前索引值 [0, capacity)
 * @param step     前进步数 [0, capacity)（调用方应保证不超过 capacity）
 * @param capacity 缓冲区总容量
 *
 * @return 前进 step 后的新索引 [0, capacity)
 */
static size_t rb_advance_index(size_t index, size_t step, size_t capacity)
{
    index += step;
    if (index >= capacity) {
        index -= capacity;
    }
    return index;
}

/* ============================================================================
 * 初始化 / 复位
 * ==========================================================================*/

rb_status_t rb_init(ring_buffer_t *rb, uint8_t *memory, size_t size)
{
    /* ---- 参数校验 ------------------------------------------------------*/
    if (rb == NULL || memory == NULL || size == 0U) {
        return RB_STATUS_INVALID_ARG;
    }

    /* ---- 挂载外部内存，所有指针归零 -----------------------------------*/
    rb->buffer   = memory;
    rb->capacity = size;
    rb->head     = 0U;
    rb->tail     = 0U;
    rb->count    = 0U;

    return RB_STATUS_OK;
}

rb_status_t rb_reset(ring_buffer_t *rb)
{
    if (rb == NULL || rb->buffer == NULL || rb->capacity == 0U) {
        return RB_STATUS_INVALID_ARG;
    }

    /* 仅复位游标与计数，不清空 buffer 内容 */
    rb->head  = 0U;
    rb->tail  = 0U;
    rb->count = 0U;

    return RB_STATUS_OK;
}

/* ============================================================================
 * 单字节操作
 * ==========================================================================*/

rb_status_t rb_push(ring_buffer_t *rb, uint8_t value)
{
    /* ---- 参数校验 ------------------------------------------------------*/
    if (rb == NULL || rb->buffer == NULL || rb->capacity == 0U) {
        return RB_STATUS_INVALID_ARG;
    }

    /* ---- 满则拒绝写入 --------------------------------------------------*/
    if (rb->count == rb->capacity) {
        return RB_STATUS_FULL;
    }

    /* ---- 写入数据，移动写游标，递增计数 --------------------------------*/
    rb->buffer[rb->head] = value;
    rb->head = rb_advance_index(rb->head, 1U, rb->capacity);
    rb->count++;

    return RB_STATUS_OK;
}

rb_status_t rb_pop(ring_buffer_t *rb, uint8_t *value)
{
    /* ---- 参数校验 ------------------------------------------------------*/
    if (rb == NULL || value == NULL || rb->buffer == NULL || rb->capacity == 0U) {
        return RB_STATUS_INVALID_ARG;
    }

    /* ---- 空则拒绝读取 --------------------------------------------------*/
    if (rb->count == 0U) {
        return RB_STATUS_EMPTY;
    }

    /* ---- 读出数据，移动读游标，递减计数 --------------------------------*/
    *value = rb->buffer[rb->tail];
    rb->tail = rb_advance_index(rb->tail, 1U, rb->capacity);
    rb->count--;

    return RB_STATUS_OK;
}

rb_status_t rb_peek(const ring_buffer_t *rb, size_t offset, uint8_t *value)
{
    size_t index;

    /* ---- 参数校验 ------------------------------------------------------*/
    if (rb == NULL || value == NULL || rb->buffer == NULL || rb->capacity == 0U) {
        return RB_STATUS_INVALID_ARG;
    }

    /* ---- offset 越界检查 ----------------------------------------------*/
    if (offset >= rb->count) {
        return RB_STATUS_NO_DATA;
    }

    /*
     * 计算实际读取位置：
     *   tail + offset 可能超出 capacity，需要回绕
     *   由于保证了 offset < count <= capacity，回绕最多一次
     */
    index = rb->tail + offset;
    if (index >= rb->capacity) {
        index -= rb->capacity;
    }

    *value = rb->buffer[index];
    return RB_STATUS_OK;
}

/* ============================================================================
 * 批量写入
 * ==========================================================================*/

rb_status_t rb_write(ring_buffer_t *rb,
                     const uint8_t *data,
                     size_t length,
                     size_t *written)
{
    size_t free_space;
    size_t to_write;
    size_t first_chunk;
    size_t second_chunk;

    /* ---- 提前清零输出参数 ----------------------------------------------*/
    if (written != NULL) {
        *written = 0U;
    }

    /* ---- 参数校验 ------------------------------------------------------*/
    if (rb == NULL || data == NULL || rb->buffer == NULL || rb->capacity == 0U) {
        return RB_STATUS_INVALID_ARG;
    }

    /* ---- 请求长度为 0 直接返回成功 -------------------------------------*/
    if (length == 0U) {
        return RB_STATUS_OK;
    }

    /* ---- 计算剩余空间 --------------------------------------------------*/
    free_space = rb->capacity - rb->count;
    if (free_space == 0U) {
        return RB_STATUS_FULL;
    }

    /* ---- 取 min(请求长度, 剩余空间) ------------------------------------*/
    to_write = (length <= free_space) ? length : free_space;

    /*
     * ---- 回绕处理：分两段拷贝 -------------------------------------------
     *
     * 由于缓冲区是线性数组，head 之后的空间可能不足以容纳 to_write 字节。
     * 此时需要分成两段：
     *   第一段：从 head 到 buffer 末尾
     *   第二段：从 buffer 开头到剩余部分
     *
     * 布局示意（W = 已写，F = 空闲，H = head，T = tail）：
     *
     *     0     T     H         capacity
     *     +-----+-----+-------------+
     *     | FFF | WWW | FFFFFFFFFFF |
     *     +-----+-----+-------------+
     *           第一段   ←  第二段
     *
     * 回绕发生在第一段不够用时，数据从 buffer[0] 继续存。
     */
    first_chunk = rb->capacity - rb->head;
    if (first_chunk > to_write) {
        first_chunk = to_write;
    }

    if (first_chunk > 0U) {
        (void)memcpy(&rb->buffer[rb->head], data, first_chunk);
    }

    second_chunk = to_write - first_chunk;
    if (second_chunk > 0U) {
        (void)memcpy(&rb->buffer[0], &data[first_chunk], second_chunk);
    }

    /* ---- 更新写游标与计数 ----------------------------------------------*/
    rb->head += to_write;
    if (rb->head >= rb->capacity) {
        rb->head -= rb->capacity;
    }
    rb->count += to_write;

    if (written != NULL) {
        *written = to_write;
    }

    /* ---- 判断是否完全写入 ----------------------------------------------*/
    if (to_write < length) {
        return RB_STATUS_NO_SPACE;
    }

    return RB_STATUS_OK;
}

/* ============================================================================
 * 批量读取
 * ==========================================================================*/

rb_status_t rb_read(ring_buffer_t *rb,
                    uint8_t *data,
                    size_t length,
                    size_t *read)
{
    size_t available;
    size_t to_read;
    size_t first_chunk;
    size_t second_chunk;

    /* ---- 提前清零输出参数 ----------------------------------------------*/
    if (read != NULL) {
        *read = 0U;
    }

    /* ---- 参数校验 ------------------------------------------------------*/
    if (rb == NULL || data == NULL || rb->buffer == NULL || rb->capacity == 0U) {
        return RB_STATUS_INVALID_ARG;
    }

    /* ---- 请求长度为 0 直接返回成功 -------------------------------------*/
    if (length == 0U) {
        return RB_STATUS_OK;
    }

    /* ---- 计算可用数据量 ------------------------------------------------*/
    available = rb->count;
    if (available == 0U) {
        return RB_STATUS_EMPTY;
    }

    /* ---- 取 min(请求长度, 可用数据) ------------------------------------*/
    to_read = (length <= available) ? length : available;

    /*
     * ---- 回绕处理：分两段拷贝 -------------------------------------------
     *
     * 与批量写入对称，tail 之后的空间可能不足 to_read 字节，
     * 需分两段读出：
     *   第一段：从 tail 到 buffer 末尾
     *   第二段：从 buffer 开头到剩余部分
     *
     * 布局示意（D = 有效数据，E = 空闲，H = head，T = tail）：
     *
     *     0     H     T         capacity
     *     +-----+-----+-------------+
     *     | EEE | DDD | EEEEEEEEEEE |
     *     +-----+-----+-------------+
     *           第一段   ←  第二段
     */
    first_chunk = rb->capacity - rb->tail;
    if (first_chunk > to_read) {
        first_chunk = to_read;
    }

    if (first_chunk > 0U) {
        (void)memcpy(data, &rb->buffer[rb->tail], first_chunk);
    }

    second_chunk = to_read - first_chunk;
    if (second_chunk > 0U) {
        (void)memcpy(&data[first_chunk], &rb->buffer[0], second_chunk);
    }

    /* ---- 更新读游标与计数 ----------------------------------------------*/
    rb->tail += to_read;
    if (rb->tail >= rb->capacity) {
        rb->tail -= rb->capacity;
    }
    rb->count -= to_read;

    if (read != NULL) {
        *read = to_read;
    }

    /* ---- 判断是否完全读出 ----------------------------------------------*/
    if (to_read < length) {
        return RB_STATUS_NO_DATA;
    }

    return RB_STATUS_OK;
}

/* ============================================================================
 * 状态查询
 * ==========================================================================*/

size_t rb_size(const ring_buffer_t *rb)
{
    if (rb == NULL || rb->buffer == NULL || rb->capacity == 0U) {
        return 0U;
    }
    return rb->count;
}

size_t rb_capacity(const ring_buffer_t *rb)
{
    if (rb == NULL) {
        return 0U;
    }
    return rb->capacity;
}

size_t rb_free_space(const ring_buffer_t *rb)
{
    if (rb == NULL || rb->buffer == NULL || rb->capacity == 0U) {
        return 0U;
    }
    return rb->capacity - rb->count;
}

int rb_is_empty(const ring_buffer_t *rb)
{
    return (rb_size(rb) == 0U) ? 1 : 0;
}

int rb_is_full(const ring_buffer_t *rb)
{
    if (rb == NULL || rb->buffer == NULL || rb->capacity == 0U) {
        return 0;
    }
    return (rb->count == rb->capacity) ? 1 : 0;
}
