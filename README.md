# Ring Buffer (C / C++)

一个轻量级、可移植的字节环形缓冲区库，采用 **1 个头文件 + 1 个源文件** 实现：

- `ring_buffer.h`
- `ring_buffer.c`

同时提供完整测试用例：

- `test_main.c`

## 特性

- 纯 C（C11）实现，接口可直接被 C/C++ 调用（`extern "C"`）
- 库内部不使用动态内存，缓冲区内存由调用方提供
- 支持单字节与批量读写
- 支持回绕（wrap-around）场景
- API 返回明确状态码，便于上层业务处理
- 注释为中文 Doxygen 风格，便于维护和移植

## 目录结构

```text
.
├── ring_buffer.h
├── ring_buffer.c
├── test_main.c
├── Makefile
└── README.md
```

## 快速开始

### 1) 编译库与测试

```bash
make
```

会生成：

- 静态库：`libring_buffer.a`
- 测试程序：`test_ringbuf`

### 2) 运行测试

```bash
make run
```

### 3) 清理构建产物

```bash
make clean
```

## Makefile 目标说明

- `make` / `make all`：编译静态库和测试程序
- `make lib`：仅编译静态库 `libring_buffer.a`
- `make test`：仅编译测试程序 `test_ringbuf`
- `make run`：运行测试程序
- `make clean`：删除对象文件、静态库和测试程序

## 接口概览

### 初始化与复位

- `rb_init(ring_buffer_t *rb, uint8_t *memory, size_t size)`
- `rb_reset(ring_buffer_t *rb)`

### 单字节操作

- `rb_push(ring_buffer_t *rb, uint8_t value)`
- `rb_pop(ring_buffer_t *rb, uint8_t *value)`
- `rb_peek(const ring_buffer_t *rb, size_t offset, uint8_t *value)`

### 批量操作

- `rb_write(ring_buffer_t *rb, const uint8_t *data, size_t length, size_t *written)`
- `rb_read(ring_buffer_t *rb, uint8_t *data, size_t length, size_t *read)`

### 状态查询

- `rb_size(const ring_buffer_t *rb)`
- `rb_capacity(const ring_buffer_t *rb)`
- `rb_free_space(const ring_buffer_t *rb)`
- `rb_is_empty(const ring_buffer_t *rb)`
- `rb_is_full(const ring_buffer_t *rb)`

## 状态码说明

`rb_status_t` 主要状态码：

- `RB_STATUS_OK`：操作成功
- `RB_STATUS_INVALID_ARG`：参数无效
- `RB_STATUS_EMPTY`：缓冲区为空
- `RB_STATUS_FULL`：缓冲区已满
- `RB_STATUS_NO_SPACE`：批量写入时空间不足（已尽量写入）
- `RB_STATUS_NO_DATA`：批量读取时数据不足（已尽量读取）

## 最小使用示例

```c
#include <stdint.h>
#include "ring_buffer.h"

int main(void)
{
    uint8_t mem[128];
    ring_buffer_t rb;

    if (rb_init(&rb, mem, sizeof(mem)) != RB_STATUS_OK) {
        return 1;
    }

    rb_push(&rb, 0x11);
    rb_push(&rb, 0x22);

    uint8_t v = 0;
    rb_pop(&rb, &v); /* v = 0x11 */

    return 0;
}
```

## 测试覆盖说明

`test_main.c` 当前覆盖：

- 全部公开 API 的正常路径
- 参数非法路径（NULL / size=0 等）
- 空/满边界行为
- 回绕读写正确性
- 部分读写行为（`NO_SPACE` / `NO_DATA`）
- 容量为 1 的极端场景
- 多轮循环压测与混合读写

## 移植建议

- 该库仅依赖标准头：`stddef.h`、`stdint.h`、`string.h`
- 若目标平台不适合 `memcpy`，可替换为平台实现
- 多线程/中断并发访问时，请在外部加锁或关中断保护

