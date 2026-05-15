/**
 * @file ring_buffer.h
 * @brief 轻量级环形缓冲区（循环队列）库
 *
 * ============================================================================
 * 设计目标：
 * 1) 纯 ANSI C 实现，简单可移植
 * 2) 接口清晰，适合嵌入式及桌面项目
 * 3) C/C++ 混合编译兼容
 * 4) 库内部不涉及动态内存分配，内存由调用方提供
 *
 * 线程安全：
 *   本库内部不提供任何同步保护。若在多线程环境下使用，
 *   调用方需自行加锁（如 mutex / 关中断）保护 rb_* 系列调用。
 *
 * 使用示例：
 * @code
 *     uint8_t mem[256];
 *     ring_buffer_t rb;
 *
 *     rb_init(&rb, mem, sizeof(mem));
 *     rb_push(&rb, 0xAA);
 *     rb_push(&rb, 0xBB);
 *
 *     uint8_t val;
 *     rb_pop(&rb, &val);   // val = 0xAA
 * @endcode
 * ============================================================================
 */

#ifndef RING_BUFFER_H
#define RING_BUFFER_H

/**
 * @defgroup version 版本号
 * @{
 */
#define RING_BUFFER_VERSION_MAJOR 1 /**< 主版本号：不兼容的 API 变更时递增 */
#define RING_BUFFER_VERSION_MINOR 0 /**< 次版本号：向下兼容的功能新增时递增 */
#define RING_BUFFER_VERSION_PATCH 0 /**< 修订号：向下兼容的问题修正时递增 */
/** @} */

#include <stddef.h>   /* size_t */
#include <stdint.h>   /* uint8_t */

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * 状态码
 * ==========================================================================*/

/**
 * @enum rb_status_t
 * @brief 所有 API 统一返回的状态码
 *
 * 调用方可据此判断操作是否成功及失败原因。
 */
typedef enum rb_status {
    RB_STATUS_OK          = 0, /**< 操作成功                              */
    RB_STATUS_INVALID_ARG,     /**< 参数无效（NULL 指针 / 容量为 0）      */
    RB_STATUS_EMPTY,           /**< 缓冲区为空，无数据可读               */
    RB_STATUS_FULL,            /**< 缓冲区已满，无空间可写               */
    RB_STATUS_NO_SPACE,        /**< 批量写入时部分数据未能写入           */
    RB_STATUS_NO_DATA          /**< 批量读取时实际数据量不足              */
} rb_status_t;

/* ============================================================================
 * 环形缓冲区句柄
 * ==========================================================================*/

/**
 * @struct ring_buffer
 * @brief 环形缓冲区句柄
 *
 * 所有字段均为公有，方便调试与裸机直接访问；
 * 但建议调用方仅作为只读使用，修改请通过 API 完成。
 *
 * @note 内部使用 head（写指针）和 tail（读指针）两个游标，
 *       配合 count（有效数据计数）来区分"空"与"满"两种状态。
 *       相比只靠 head == tail 的判断方式，此方案能充分利用全部容量。
 */
typedef struct ring_buffer {
    uint8_t *buffer;   /**< 数据存储区指针，由调用方传入的外部内存   */
    size_t   capacity; /**< 缓冲区总容量（字节数），必须 > 0          */
    size_t   head;     /**< 写游标，指向下一个写入位置 [0, capacity)  */
    size_t   tail;     /**< 读游标，指向下一个读出位置 [0, capacity)  */
    size_t   count;    /**< 当前已存储的有效数据字节数                */
} ring_buffer_t;

/* ============================================================================
 * 初始化 / 复位
 * ==========================================================================*/

/**
 * @brief 初始化环形缓冲区
 *
 * 调用方需提前分配一块连续内存作为数据存储区，通过 memory/size 传入。
 * 初始化后 head = tail = count = 0，缓冲区处于空状态。
 *
 * @param[out]  rb      环形缓冲区句柄（指针）
 * @param[in]   memory  外部提供的存储区首地址
 * @param[in]   size    存储区大小（字节）
 *
 * @retval RB_STATUS_OK          初始化成功
 * @retval RB_STATUS_INVALID_ARG rb / memory 为 NULL，或 size == 0
 *
 * @warning memory 指向的内存必须在环形缓冲区生命周期内保持有效，
 *          且不会被调用方挪作他用。
 */
rb_status_t rb_init(ring_buffer_t *rb, uint8_t *memory, size_t size);

/**
 * @brief 复位环形缓冲区
 *
 * 将 head、tail、count 全部清零，逻辑上丢弃所有已有数据。
 * 不对存储区做擦除操作。
 *
 * @param[in,out]  rb  环形缓冲区句柄
 *
 * @retval RB_STATUS_OK          复位成功
 * @retval RB_STATUS_INVALID_ARG 参数无效
 */
rb_status_t rb_reset(ring_buffer_t *rb);

/* ============================================================================
 * 单字节操作
 * ==========================================================================*/

/**
 * @brief 向缓冲区写入一个字节
 *
 * @param[in,out]  rb     环形缓冲区句柄
 * @param[in]      value  待写入的字节
 *
 * @retval RB_STATUS_OK    写入成功
 * @retval RB_STATUS_FULL  缓冲区已满，写入被拒绝
 */
rb_status_t rb_push(ring_buffer_t *rb, uint8_t value);

/**
 * @brief 从缓冲区读出一个字节，并将其从缓冲区中移除
 *
 * @param[in,out]  rb     环形缓冲区句柄
 * @param[out]     value  存放读出字节的变量指针
 *
 * @retval RB_STATUS_OK     读取成功
 * @retval RB_STATUS_EMPTY  缓冲区无数据
 */
rb_status_t rb_pop(ring_buffer_t *rb, uint8_t *value);

/**
 * @brief 窥视缓冲区中的某个字节（不移除）
 *
 * @param[in]   rb      环形缓冲区句柄（const）
 * @param[in]   offset  相对于读指针的偏移量；0 表示下一个将被读出的字节
 * @param[out]  value   存放窥视结果的变量指针
 *
 * @retval RB_STATUS_OK      读取成功
 * @retval RB_STATUS_NO_DATA offset 超出当前有效数据范围
 */
rb_status_t rb_peek(const ring_buffer_t *rb, size_t offset, uint8_t *value);

/* ============================================================================
 * 批量操作（支持回绕的连续内存拷贝）
 * ==========================================================================*/

/**
 * @brief 批量写入多个字节
 *
 * 本函数会尽量写入，直到缓冲区满为止。
 * 若请求的数据不能完全写入，仍会写入尽可能多的字节，
 * 并通过 written 参数返回实际写入数量，然后返回 RB_STATUS_NO_SPACE。
 *
 * @param[in,out]  rb      环形缓冲区句柄
 * @param[in]      data    待写入数据的源指针
 * @param[in]      length   请求写入的字节数
 * @param[out]     written  可选参数，不为 NULL 时返回实际写入字节数
 *
 * @retval RB_STATUS_OK       全部写入成功
 * @retval RB_STATUS_FULL     缓冲区已满，无一字节写入
 * @retval RB_STATUS_NO_SPACE 仅写入部分数据，缓冲区已无剩余空间
 *
 * @note 内部自动处理跨越缓冲区边界的回绕拷贝，调用方无需关注。
 */
rb_status_t rb_write(ring_buffer_t *rb,
                     const uint8_t *data,
                     size_t length,
                     size_t *written);

/**
 * @brief 批量读出多个字节
 *
 * 本函数会尽量读出，直到缓冲区空为止。
 * 若请求的数据量超出可用数据，仍会读出尽可能多的字节，
 * 并通过 read 参数返回实际读出数量，然后返回 RB_STATUS_NO_DATA。
 *
 * @param[in,out]  rb      环形缓冲区句柄
 * @param[out]     data    存放读出数据的目标指针
 * @param[in]      length   请求读出的字节数
 * @param[out]     read    可选参数，不为 NULL 时返回实际读出字节数
 *
 * @retval RB_STATUS_OK       全部读出成功
 * @retval RB_STATUS_EMPTY    缓冲区为空，无一字节读出
 * @retval RB_STATUS_NO_DATA  仅读出部分数据，缓冲区已空
 */
rb_status_t rb_read(ring_buffer_t *rb,
                    uint8_t *data,
                    size_t length,
                    size_t *read);

/* ============================================================================
 * 状态查询
 * ==========================================================================*/

/**
 * @brief 获取当前缓冲区中有效数据字节数
 *
 * @param[in]  rb  环形缓冲区句柄（const）
 *
 * @return 有效数据字节数；若参数无效则返回 0
 */
size_t rb_size(const ring_buffer_t *rb);

/**
 * @brief 获取缓冲区总容量
 *
 * @param[in]  rb  环形缓冲区句柄（const）
 *
 * @return 总容量（字节）；若 rb 为 NULL 则返回 0
 */
size_t rb_capacity(const ring_buffer_t *rb);

/**
 * @brief 获取缓冲区剩余可写空间（字节数）
 *
 * @param[in]  rb  环形缓冲区句柄（const）
 *
 * @return 剩余可用字节数；若参数无效则返回 0
 */
size_t rb_free_space(const ring_buffer_t *rb);

/**
 * @brief 判断缓冲区是否为空
 *
 * @param[in]  rb  环形缓冲区句柄（const）
 *
 * @return 空返回 1（非零），非空返回 0
 */
int rb_is_empty(const ring_buffer_t *rb);

/**
 * @brief 判断缓冲区是否已满
 *
 * @param[in]  rb  环形缓冲区句柄（const）
 *
 * @return 满返回 1（非零），未满返回 0
 */
int rb_is_full(const ring_buffer_t *rb);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* RING_BUFFER_H */
